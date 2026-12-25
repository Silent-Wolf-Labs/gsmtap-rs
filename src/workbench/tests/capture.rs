use super::{
    build_router_with_capture, config, receive_loop_with_capture, socket, store, wait_for_records,
};
use crate::workbench::{
    capture::CaptureControl,
    config::Mode,
    network::{inspection_worker_until, udp_receiver_until},
};
use axum::{
    body::Body,
    http::{Request, StatusCode},
};
use http_body_util::BodyExt;
use std::sync::Arc;
use tokio::{
    sync::{broadcast, mpsc},
    time::{Duration, timeout},
};
use tower::ServiceExt;

const PACKET: [u8; 17] = [2, 4, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0xca];

#[tokio::test]
async fn paused_capture_counts_traffic_without_history_or_sse() {
    let receiver = socket().await;
    let receiver_addr = receiver.local_addr().unwrap();
    let source = socket().await;
    let store = store();
    let control = CaptureControl::default();
    control.set_paused(true);
    let mut events = store.subscribe();
    let task = tokio::spawn(receive_loop_with_capture(
        receiver,
        store.clone(),
        Mode::Listen,
        None,
        control,
    ));
    source.send_to(&PACKET, receiver_addr).await.unwrap();
    timeout(Duration::from_secs(1), async {
        while store.counters().snapshot().received < 1 {
            tokio::task::yield_now().await;
        }
    })
    .await
    .unwrap();
    assert_eq!(store.counters().snapshot().capture_skipped, 1);
    assert!(store.list().await.is_empty());
    assert!(
        timeout(Duration::from_millis(30), events.recv())
            .await
            .is_err()
    );
    task.abort();
}

#[tokio::test]
async fn paused_relay_does_not_forward_and_counts_skipped() {
    let target = socket().await;
    let receiver = socket().await;
    let receiver_addr = receiver.local_addr().unwrap();
    let source = socket().await;
    let store = store();
    let control = CaptureControl::default();
    control.set_paused(true);
    let task = tokio::spawn(receive_loop_with_capture(
        receiver,
        store.clone(),
        Mode::Relay,
        Some(target.local_addr().unwrap().to_string()),
        control,
    ));
    source.send_to(&PACKET, receiver_addr).await.unwrap();
    timeout(Duration::from_secs(1), async {
        while store.counters().snapshot().received < 1 {
            tokio::task::yield_now().await;
        }
    })
    .await
    .unwrap();
    let mut forwarded = [0u8; 64];
    assert!(
        timeout(Duration::from_millis(50), target.recv_from(&mut forwarded))
            .await
            .is_err()
    );
    assert!(store.list().await.is_empty());
    assert_eq!(store.counters().snapshot().forward_sent, 0);
    assert_eq!(store.counters().snapshot().capture_skipped, 1);
    task.abort();
}

#[tokio::test]
async fn paused_queue_drop_counts_both_skip_and_ingress_drop() {
    let receiver = socket().await;
    let receiver_addr = receiver.local_addr().unwrap();
    let source = socket().await;
    let store = store();
    let control = CaptureControl::default();
    control.set_paused(true);
    // Nothing reads the queue, so it holds the first packet and drops the rest.
    let (ingress_tx, _ingress_rx) = mpsc::channel(1);
    let (shutdown, _) = broadcast::channel(1);
    let task = tokio::spawn(udp_receiver_until(
        Arc::new(receiver),
        ingress_tx,
        store.clone(),
        control,
        shutdown.subscribe(),
    ));
    for _ in 0..3 {
        source.send_to(&PACKET, receiver_addr).await.unwrap();
    }
    timeout(Duration::from_secs(1), async {
        while store.counters().snapshot().received < 3 {
            tokio::task::yield_now().await;
        }
    })
    .await
    .unwrap();
    assert_eq!(store.counters().snapshot().capture_skipped, 3);
    assert_eq!(store.counters().snapshot().ingress_dropped, 2);
    task.abort();
}

#[tokio::test]
async fn receive_time_snapshot_wins_when_capture_resumes_before_processing() {
    let receiver = socket().await;
    let receiver_addr = receiver.local_addr().unwrap();
    let source = socket().await;
    let store = store();
    let control = CaptureControl::default();
    let (ingress_tx, ingress_rx) = mpsc::channel(8);
    let (shutdown, _) = broadcast::channel(1);
    let receiving = tokio::spawn(udp_receiver_until(
        Arc::new(receiver),
        ingress_tx,
        store.clone(),
        control.clone(),
        shutdown.subscribe(),
    ));
    control.set_paused(true);
    source.send_to(&PACKET, receiver_addr).await.unwrap();
    timeout(Duration::from_secs(1), async {
        while store.counters().snapshot().received < 1 {
            tokio::task::yield_now().await;
        }
    })
    .await
    .unwrap();
    control.set_paused(false);
    // Processing starts only now, with capture already resumed.
    let processing = tokio::spawn(inspection_worker_until(
        ingress_rx,
        store.clone(),
        Mode::Listen,
        None,
        shutdown.subscribe(),
    ));
    source.send_to(&PACKET, receiver_addr).await.unwrap();
    // Packets are processed in order, so the first was skipped, not delayed.
    wait_for_records(&store, 1).await;
    assert_eq!(store.counters().snapshot().received, 2);
    assert_eq!(store.list().await.len(), 1);
    receiving.abort();
    processing.abort();
}

#[tokio::test]
async fn capture_endpoint_is_idempotent_and_status_reflects_it() {
    let control = CaptureControl::default();
    let forward = socket().await;
    let router = build_router_with_capture(
        config(
            Mode::Relay,
            "127.0.0.1:4729".parse().unwrap(),
            Some(forward.local_addr().unwrap().to_string()),
        ),
        store(),
        Arc::new(socket().await),
        control,
    );
    for paused in [true, true, false] {
        let response = router
            .clone()
            .oneshot(
                Request::put("/api/capture")
                    .header("content-type", "application/json")
                    .body(Body::from(
                        serde_json::json!({"paused": paused}).to_string(),
                    ))
                    .unwrap(),
            )
            .await
            .unwrap();
        assert_eq!(response.status(), StatusCode::OK);
        let body = response.into_body().collect().await.unwrap().to_bytes();
        let json: serde_json::Value = serde_json::from_slice(&body).unwrap();
        assert_eq!(json["capturePaused"], paused);
    }
}

#[tokio::test]
async fn paused_capture_does_not_suppress_explicit_tx_records() {
    let target = socket().await;
    let store = store();
    store
        .record(crate::workbench::dto::record_from_bytes(
            "RX",
            Mode::Modify,
            "peer".into(),
            &PACKET,
        ))
        .await;
    let control = CaptureControl::default();
    control.set_paused(true);
    let router = build_router_with_capture(
        config(
            Mode::Modify,
            "127.0.0.1:4729".parse().unwrap(),
            Some(target.local_addr().unwrap().to_string()),
        ),
        store.clone(),
        Arc::new(socket().await),
        control,
    );
    let response = router
        .oneshot(
            Request::post("/api/packets/1/replay")
                .body(Body::empty())
                .unwrap(),
        )
        .await
        .unwrap();
    assert_eq!(response.status(), StatusCode::OK);
    let mut bytes = [0u8; 64];
    let (length, _) = target.recv_from(&mut bytes).await.unwrap();
    assert_eq!(&bytes[..length], &PACKET);
    assert_eq!(store.list().await.len(), 2);
    assert_eq!(store.list().await[1].direction, "TX");
}
