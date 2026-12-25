use std::{net::SocketAddr, sync::Arc};

use axum::{Router, routing::get};
use tokio::net::UdpSocket;
use tokio::sync::{broadcast, mpsc};

use super::{
    api::{self, AppState},
    assets,
    capture::CaptureControl,
    config::{Config, Mode},
    dto::{now_ms, record_from_bytes},
    history::PacketStore,
    runtime::RuntimeHandle,
};

const MAX_UDP_DATAGRAM_SIZE: usize = 65_535;

pub fn build_router_with_runtime(
    config: Config,
    store: Arc<PacketStore>,
    sender: Arc<UdpSocket>,
    capture: CaptureControl,
    runtime: RuntimeHandle,
) -> Router {
    let state = AppState {
        config,
        store,
        sender,
        capture,
        runtime,
    };
    Router::new()
        .route("/api/status", get(api::status))
        .route("/api/mode", axum::routing::put(api::change_mode))
        .route(
            "/api/listen",
            axum::routing::put(api::change_listen_address),
        )
        .route("/api/capture", axum::routing::put(api::set_capture))
        .route("/api/packets", get(api::packets).delete(api::clear_packets))
        .route(
            "/api/packets/forward",
            axum::routing::post(api::forward_packets),
        )
        .route("/api/events", get(api::events))
        .route("/api/encode-send", axum::routing::post(api::encode_send))
        .route("/api/packets/{id}/replay", axum::routing::post(api::replay))
        .route(
            "/api/packets/{id}/modify-send",
            axum::routing::post(api::modify_send),
        )
        .route(
            "/api/packets/{id}/modify-preview",
            axum::routing::post(api::modify_preview),
        )
        .merge(assets::router())
        .with_state(state)
}

pub async fn run(
    config: Config,
    store: Arc<PacketStore>,
) -> Result<(), Box<dyn std::error::Error + Send + Sync>> {
    let sender = Arc::new(UdpSocket::bind("0.0.0.0:0").await?);
    let capture = CaptureControl::default();
    let runtime = RuntimeHandle::start(config.clone(), store.clone(), capture.clone()).await?;
    let router = build_router_with_runtime(
        config.clone(),
        store.clone(),
        sender.clone(),
        capture.clone(),
        runtime,
    );
    let http_listen = config.http_listen;
    let listener = tokio::net::TcpListener::bind(http_listen)
        .await
        .map_err(|error| {
            std::io::Error::new(
                error.kind(),
                format!("cannot serve HTTP on {http_listen}: {error}"),
            )
        })?;
    // Open event streams never finish, so stop serving instead of draining them.
    tokio::select! {
        result = axum::serve(listener, router) => result?,
        () = shutdown_signal() => {}
    }
    Ok(())
}

/// Resolves on Ctrl-C or, on Unix, SIGTERM, which container runtimes send to
/// stop the workbench. A signal that cannot be watched never resolves.
async fn shutdown_signal() {
    let ctrl_c = async {
        if tokio::signal::ctrl_c().await.is_err() {
            std::future::pending::<()>().await;
        }
    };
    #[cfg(unix)]
    let terminate = async {
        use tokio::signal::unix::{SignalKind, signal};
        match signal(SignalKind::terminate()) {
            Ok(mut terminate) => {
                terminate.recv().await;
            }
            Err(_) => std::future::pending::<()>().await,
        }
    };
    #[cfg(not(unix))]
    let terminate = std::future::pending::<()>();
    tokio::select! {
        () = ctrl_c => {}
        () = terminate => {}
    }
}

pub(crate) struct ReceivedDatagram {
    bytes: Vec<u8>,
    peer: SocketAddr,
    timestamp_ms: u128,
    capture_enabled: bool,
}

pub(crate) async fn udp_receiver_until(
    socket: Arc<UdpSocket>,
    ingress: mpsc::Sender<ReceivedDatagram>,
    store: Arc<PacketStore>,
    capture: CaptureControl,
    mut shutdown: broadcast::Receiver<()>,
) -> Result<(), std::io::Error> {
    let mut buffer = vec![0u8; MAX_UDP_DATAGRAM_SIZE];
    loop {
        let (length, peer) = tokio::select! {
            _ = shutdown.recv() => return Ok(()),
            result = socket.recv_from(&mut buffer) => result?,
        };
        store.counters().received();
        let capture_enabled = !capture.is_paused();
        if !capture_enabled {
            store.counters().capture_skipped();
        }
        let datagram = ReceivedDatagram {
            bytes: buffer[..length].to_vec(),
            peer,
            timestamp_ms: now_ms(),
            capture_enabled,
        };
        match ingress.try_send(datagram) {
            Ok(()) => {}
            Err(mpsc::error::TrySendError::Full(_)) => store.counters().ingress_dropped(),
            Err(mpsc::error::TrySendError::Closed(_)) => return Ok(()),
        }
    }
}

pub(crate) async fn inspection_worker_until(
    mut ingress: mpsc::Receiver<ReceivedDatagram>,
    store: Arc<PacketStore>,
    mode: Mode,
    destination: Option<String>,
    mut shutdown: broadcast::Receiver<()>,
) -> Result<(), std::io::Error> {
    loop {
        let datagram = tokio::select! {
            _ = shutdown.recv() => return Ok(()),
            datagram = ingress.recv() => match datagram {
                Some(datagram) => datagram,
                None => return Ok(()),
            },
        };
        inspect_datagram(datagram, &store, mode, destination.as_deref()).await;
    }
}

async fn inspect_datagram(
    datagram: ReceivedDatagram,
    store: &PacketStore,
    mode: Mode,
    destination: Option<&str>,
) {
    let bytes = &datagram.bytes;
    let mut record = record_from_bytes("RX", mode, datagram.peer.to_string(), bytes);
    if record.parse_error.is_some() {
        store.counters().parse_failed();
    }
    record.timestamp_ms = datagram.timestamp_ms;
    record.destination = destination.map(String::from);
    record.reference_case = store.references().case(bytes).map(String::from);
    if record.reference_case.is_some() {
        store.counters().reference_matched();
    }
    if datagram.capture_enabled {
        store.record(record).await;
    }
}
