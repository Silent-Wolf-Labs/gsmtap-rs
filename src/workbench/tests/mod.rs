use std::{sync::Arc, time::Duration};

use super::{
    capture::CaptureControl,
    config::{Config, Mode},
    history::PacketStore,
    network::{build_router_with_runtime, inspection_worker_until, udp_receiver_until},
    runtime::RuntimeHandle,
};
use axum::Router;
use tokio::{
    net::UdpSocket,
    sync::{broadcast, mpsc},
};

async fn wait_for_records(store: &PacketStore, count: usize) {
    tokio::time::timeout(Duration::from_secs(1), async {
        while store.list().await.len() < count {
            tokio::task::yield_now().await;
        }
    })
    .await
    .expect("packet history did not reach the expected size");
}

fn config(mode: Mode, listen: std::net::SocketAddr, forward: Option<String>) -> Config {
    Config::from_values(mode, listen, forward, "127.0.0.1:0".parse().unwrap(), 8, 16).unwrap()
}

async fn socket() -> UdpSocket {
    UdpSocket::bind("127.0.0.1:0").await.unwrap()
}

fn store() -> Arc<PacketStore> {
    Arc::new(PacketStore::new(8))
}

fn build_router(config: Config, store: Arc<PacketStore>, sender: Arc<UdpSocket>) -> Router {
    build_router_with_capture(config, store, sender, CaptureControl::default())
}

fn build_router_with_capture(
    config: Config,
    store: Arc<PacketStore>,
    sender: Arc<UdpSocket>,
    capture: CaptureControl,
) -> Router {
    let runtime = RuntimeHandle::detached(config.clone(), store.clone(), capture.clone());
    build_router_with_runtime(config, store, sender, capture, runtime)
}

/// Runs the receiver and the worker as the runtime does, until aborted.
async fn receive_loop(
    socket: UdpSocket,
    store: Arc<PacketStore>,
    mode: Mode,
    forward: Option<String>,
) -> Result<(), std::io::Error> {
    receive_loop_with_capture(socket, store, mode, forward, CaptureControl::default()).await
}

async fn receive_loop_with_capture(
    socket: UdpSocket,
    store: Arc<PacketStore>,
    mode: Mode,
    forward: Option<String>,
    capture: CaptureControl,
) -> Result<(), std::io::Error> {
    let (ingress_tx, ingress_rx) = mpsc::channel(16);
    let (shutdown, _) = broadcast::channel(1);
    tokio::select! {
        result = udp_receiver_until(Arc::new(socket), ingress_tx, store.clone(), capture, shutdown.subscribe()) => result,
        result = inspection_worker_until(ingress_rx, store, mode, forward, shutdown.subscribe()) => result,
    }
}

mod api;
mod assets;
mod capture;
mod config;
mod forwarding;
mod history;
mod modes;
mod reference;
