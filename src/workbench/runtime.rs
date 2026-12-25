use std::{io, sync::Arc};

#[cfg(test)]
use std::net::SocketAddr;

use tokio::{
    net::UdpSocket,
    sync::{Mutex, broadcast},
    task::JoinHandle,
};

use super::{
    capture::CaptureControl,
    config::{Config, Mode},
    forward,
    history::PacketStore,
    network::{inspection_worker_until, udp_receiver_until},
};

struct PipelineHandle {
    shutdown: broadcast::Sender<()>,
    intake: JoinHandle<Result<(), io::Error>>,
    processing: JoinHandle<Result<(), io::Error>>,
}

impl PipelineHandle {
    fn start(
        config: &Config,
        mode: Mode,
        forward: Option<String>,
        receiver: Arc<UdpSocket>,
        store: Arc<PacketStore>,
        capture: CaptureControl,
    ) -> Self {
        let (ingress_tx, ingress_rx) = tokio::sync::mpsc::channel(config.ingress_capacity);
        let (shutdown, _) = broadcast::channel(1);
        let intake = tokio::spawn(udp_receiver_until(
            receiver,
            ingress_tx,
            store.clone(),
            capture,
            shutdown.subscribe(),
        ));
        let processing = tokio::spawn(inspection_worker_until(
            ingress_rx,
            store,
            mode,
            forward,
            shutdown.subscribe(),
        ));
        Self {
            shutdown,
            intake,
            processing,
        }
    }

    /// Whether both tasks still run. They only end by themselves after an error.
    fn is_running(&self) -> bool {
        !self.intake.is_finished() && !self.processing.is_finished()
    }

    async fn stop(self) -> Result<(), io::Error> {
        let _ = self.shutdown.send(());
        let intake = self
            .intake
            .await
            .map_err(join_error)
            .and_then(|result| result);
        let processing = self
            .processing
            .await
            .map_err(join_error)
            .and_then(|result| result);
        intake.and(processing)
    }
}

fn invalid_input(error: impl Into<Box<dyn std::error::Error + Send + Sync>>) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidInput, error)
}

fn join_error(error: tokio::task::JoinError) -> io::Error {
    io::Error::other(format!("pipeline task failed: {error}"))
}

struct RuntimeState {
    mode: Mode,
    forward: Option<String>,
    listen_address: std::net::SocketAddr,
    receiver: Option<Arc<UdpSocket>>,
    pipeline: Option<PipelineHandle>,
}

impl RuntimeState {
    fn receive_state(&self) -> ReceiveState {
        match &self.pipeline {
            Some(pipeline) if pipeline.is_running() => ReceiveState::Listening,
            _ => ReceiveState::Stopped,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, serde::Serialize)]
#[serde(rename_all = "lowercase")]
pub enum ReceiveState {
    Listening,
    Stopped,
}

pub struct RuntimeStatus {
    pub mode: Mode,
    pub forward: Option<String>,
    pub listen_address: std::net::SocketAddr,
    pub receive_state: ReceiveState,
}

struct RuntimeInner {
    config: Config,
    store: Arc<PacketStore>,
    capture: CaptureControl,
    state: Mutex<RuntimeState>,
    transition: Mutex<()>,
}

impl RuntimeInner {
    fn start_pipeline(
        &self,
        mode: Mode,
        forward: Option<String>,
        receiver: Arc<UdpSocket>,
    ) -> PipelineHandle {
        PipelineHandle::start(
            &self.config,
            mode,
            forward,
            receiver,
            self.store.clone(),
            self.capture.clone(),
        )
    }
}

#[derive(Clone)]
pub struct RuntimeHandle(Arc<RuntimeInner>);

impl RuntimeHandle {
    pub async fn start(
        config: Config,
        store: Arc<PacketStore>,
        capture: CaptureControl,
    ) -> Result<Self, io::Error> {
        let mode = config.mode;
        let forward = config.gsmtap_forward.clone();
        forward::validate(mode, forward.as_deref()).map_err(invalid_input)?;
        let receiver = Arc::new(
            UdpSocket::bind(config.gsmtap_listen)
                .await
                .map_err(|error| {
                    io::Error::new(
                        error.kind(),
                        format!(
                            "cannot listen for GSMTAP on {}: {error}",
                            config.gsmtap_listen
                        ),
                    )
                })?,
        );
        let listen_address = receiver.local_addr()?;
        let pipeline = PipelineHandle::start(
            &config,
            mode,
            forward.clone(),
            receiver.clone(),
            store.clone(),
            capture.clone(),
        );
        Ok(Self(Arc::new(RuntimeInner {
            config,
            store,
            capture,
            state: Mutex::new(RuntimeState {
                mode,
                forward,
                listen_address,
                receiver: Some(receiver),
                pipeline: Some(pipeline),
            }),
            transition: Mutex::new(()),
        })))
    }

    #[cfg(test)]
    pub fn detached(config: Config, store: Arc<PacketStore>, capture: CaptureControl) -> Self {
        let mode = config.mode;
        let forward = config.gsmtap_forward.clone();
        let listen_address = config.gsmtap_listen;
        Self(Arc::new(RuntimeInner {
            config,
            store,
            capture,
            state: Mutex::new(RuntimeState {
                mode,
                forward,
                listen_address,
                receiver: None,
                pipeline: None,
            }),
            transition: Mutex::new(()),
        }))
    }

    /// The current state, after any change in progress has finished.
    pub async fn status(&self) -> RuntimeStatus {
        let _transition = self.0.transition.lock().await;
        let state = self.0.state.lock().await;
        RuntimeStatus {
            mode: state.mode,
            forward: state.forward.clone(),
            listen_address: state.listen_address,
            receive_state: state.receive_state(),
        }
    }

    pub async fn mode(&self) -> Mode {
        self.0.state.lock().await.mode
    }

    pub async fn forward(&self) -> Option<String> {
        self.0.state.lock().await.forward.clone()
    }

    #[cfg(test)]
    pub(crate) async fn listen_addr(&self) -> Option<SocketAddr> {
        self.0
            .state
            .lock()
            .await
            .receiver
            .as_ref()
            .and_then(|socket| socket.local_addr().ok())
    }

    #[cfg(test)]
    pub async fn listen_address(&self) -> std::net::SocketAddr {
        self.0.state.lock().await.listen_address
    }

    /// Moves the listener. Requesting the current address restarts a stopped one.
    pub async fn change_listen_address(
        &self,
        requested_address: std::net::SocketAddr,
    ) -> Result<std::net::SocketAddr, io::Error> {
        if !requested_address.is_ipv4() {
            return Err(invalid_input(
                "the workbench currently supports IPv4 listen addresses only",
            ));
        }
        let _transition = self.0.transition.lock().await;
        let (mode, forward, previous_address, previous_pipeline, previous_receiver) = {
            let mut state = self.0.state.lock().await;
            if state.listen_address == requested_address
                && state.receive_state() == ReceiveState::Listening
            {
                return Ok(requested_address);
            }
            (
                state.mode,
                state.forward.clone(),
                state.listen_address,
                state.pipeline.take(),
                state.receiver.take(),
            )
        };

        if let Some(pipeline) = previous_pipeline
            && let Err(error) = pipeline.stop().await
            && requested_address != previous_address
        {
            self.restore_listener(previous_address, mode, forward, previous_receiver)
                .await;
            return Err(error);
        }
        drop(previous_receiver);

        match UdpSocket::bind(requested_address).await {
            Ok(receiver) => {
                let receiver = Arc::new(receiver);
                let active_address = receiver.local_addr()?;
                let pipeline = self.0.start_pipeline(mode, forward, receiver.clone());
                let mut state = self.0.state.lock().await;
                state.listen_address = active_address;
                state.receiver = Some(receiver);
                state.pipeline = Some(pipeline);
                Ok(active_address)
            }
            Err(error) => {
                self.restore_listener(previous_address, mode, forward, None)
                    .await;
                Err(error)
            }
        }
    }

    pub async fn change_mode(
        &self,
        mode: Mode,
        requested_forward: Option<String>,
    ) -> Result<(Mode, Option<String>), io::Error> {
        let _transition = self.0.transition.lock().await;
        let (previous_mode, previous_forward, forward) = {
            let state = self.0.state.lock().await;
            let forward = match mode {
                Mode::Listen => None,
                Mode::Relay | Mode::Modify => {
                    forward::normalize(requested_forward).or_else(|| state.forward.clone())
                }
            };
            if state.mode == mode && state.forward == forward {
                return Ok((mode, forward));
            }
            (state.mode, state.forward.clone(), forward)
        };
        forward::validate(mode, forward.as_deref()).map_err(invalid_input)?;

        let (listen_address, receiver, previous_pipeline) = {
            let mut state = self.0.state.lock().await;
            (
                state.listen_address,
                state.receiver.clone(),
                state.pipeline.take(),
            )
        };

        if let Some(pipeline) = previous_pipeline
            && let Err(error) = pipeline.stop().await
        {
            self.restore_listener(listen_address, previous_mode, previous_forward, receiver)
                .await;
            return Err(error);
        }

        let replacement = receiver.map(|receiver| {
            self.0
                .start_pipeline(mode, forward.clone(), receiver.clone())
        });
        let mut state = self.0.state.lock().await;
        state.pipeline = replacement;
        state.mode = mode;
        state.forward = forward.clone();
        drop(state);
        self.0.store.clear().await;
        Ok((mode, forward))
    }

    async fn restore_listener(
        &self,
        listen_address: std::net::SocketAddr,
        mode: Mode,
        forward: Option<String>,
        receiver: Option<Arc<UdpSocket>>,
    ) {
        let receiver = match receiver {
            Some(receiver) => Some(receiver),
            None => UdpSocket::bind(listen_address).await.ok().map(Arc::new),
        };
        let pipeline = receiver.as_ref().map(|receiver| {
            self.0
                .start_pipeline(mode, forward.clone(), receiver.clone())
        });
        let mut state = self.0.state.lock().await;
        state.listen_address = listen_address;
        state.receiver = receiver;
        state.pipeline = pipeline;
        state.mode = mode;
        state.forward = forward;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::time::Duration;

    const PACKET: [u8; 16] = [2, 4, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0];

    /// A runtime in relay mode whose receive task has died.
    async fn runtime_with_dead_intake() -> RuntimeHandle {
        let config = Config::from_values(
            Mode::Relay,
            "127.0.0.1:0".parse().unwrap(),
            Some("127.0.0.1:9000".into()),
            "127.0.0.1:0".parse().unwrap(),
            8,
            16,
        )
        .unwrap();
        let store = Arc::new(PacketStore::new(8));
        let runtime = RuntimeHandle::start(config, store, CaptureControl::default())
            .await
            .unwrap();
        let state = runtime.0.state.lock().await;
        state.pipeline.as_ref().unwrap().intake.abort();
        drop(state);
        runtime
    }

    async fn assert_receives(runtime: &RuntimeHandle, mode: Mode) {
        let store = &runtime.0.store;
        let expected = store.list().await.len() + 1;
        let source = UdpSocket::bind("127.0.0.1:0").await.unwrap();
        let listener = runtime.listen_address().await;
        source.send_to(&PACKET, listener).await.unwrap();
        tokio::time::timeout(Duration::from_secs(1), async {
            while store.list().await.len() < expected {
                tokio::task::yield_now().await;
            }
        })
        .await
        .expect("the runtime does not receive packets");
        assert_eq!(store.list().await.last().unwrap().mode, mode);
    }

    #[tokio::test]
    async fn failed_mode_change_restores_the_previous_mode() {
        let runtime = runtime_with_dead_intake().await;
        let listener = runtime.listen_address().await;

        let error = runtime.change_mode(Mode::Listen, None).await.unwrap_err();
        assert!(
            error.to_string().contains("pipeline task failed"),
            "{error}"
        );
        assert_eq!(runtime.mode().await, Mode::Relay);
        assert_eq!(runtime.forward().await.as_deref(), Some("127.0.0.1:9000"));
        assert_eq!(runtime.listen_address().await, listener);
        assert_receives(&runtime, Mode::Relay).await;

        runtime.change_mode(Mode::Listen, None).await.unwrap();
        assert_receives(&runtime, Mode::Listen).await;
    }

    #[tokio::test]
    async fn failed_listen_change_restores_the_previous_listener() {
        let runtime = runtime_with_dead_intake().await;
        let listener = runtime.listen_address().await;

        let error = runtime
            .change_listen_address("127.0.0.1:0".parse().unwrap())
            .await
            .unwrap_err();
        assert!(
            error.to_string().contains("pipeline task failed"),
            "{error}"
        );
        assert_eq!(runtime.listen_address().await, listener);
        assert_receives(&runtime, Mode::Relay).await;
    }

    #[tokio::test]
    async fn requesting_the_current_address_restarts_a_stopped_listener() {
        let runtime = runtime_with_dead_intake().await;
        let listener = runtime.listen_address().await;
        tokio::time::timeout(Duration::from_secs(1), async {
            while runtime.status().await.receive_state != ReceiveState::Stopped {
                tokio::task::yield_now().await;
            }
        })
        .await
        .expect("the status does not report the dead listener");

        assert_eq!(
            runtime.change_listen_address(listener).await.unwrap(),
            listener
        );
        let status = runtime.status().await;
        assert_eq!(status.receive_state, ReceiveState::Listening);
        assert_eq!(status.mode, Mode::Relay);
        assert_receives(&runtime, Mode::Relay).await;

        // A running listener keeps its packets and tasks.
        runtime.change_listen_address(listener).await.unwrap();
        assert_receives(&runtime, Mode::Relay).await;
    }
}
