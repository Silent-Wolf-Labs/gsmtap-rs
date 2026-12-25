use super::super::{config::Mode, dto::from_error, history::PacketStore, network::receive_loop};
use super::socket;
use std::sync::Arc;

#[tokio::test]
async fn history_evicts_oldest_packets_and_counts_evictions() {
    let receiver = socket().await;
    let receiver_addr = receiver.local_addr().unwrap();
    let source = socket().await;
    let store = Arc::new(PacketStore::new(1));
    let task = tokio::spawn(receive_loop(
        receiver,
        store.clone(),
        Mode::Listen,
        None,
        Arc::new(socket().await),
    ));
    for payload in [0xca, 0xcb] {
        source
            .send_to(
                &[2, 4, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, payload],
                receiver_addr,
            )
            .await
            .unwrap();
    }
    tokio::time::timeout(std::time::Duration::from_secs(1), async {
        while store.counters().snapshot().received < 2
            || store.counters().snapshot().history_dropped < 1
        {
            tokio::task::yield_now().await;
        }
    })
    .await
    .unwrap();
    let history = store.list().await;
    assert_eq!(history.len(), 1);
    assert!(history[0].raw_hex.ends_with("CB"));
    assert_eq!(store.counters().snapshot().history_dropped, 1);
    task.abort();
}

#[tokio::test]
async fn forward_status_updates_do_not_shrink_history() {
    let store = PacketStore::new(4);
    // Enough updates to exceed the size of the retained packets many times over.
    for id in 1..=100 {
        let peer = "127.0.0.1:9000".into();
        let record = from_error("RX", Mode::Relay, peer, &[0xde, 0xad], "bad".into());
        store.record(record).await;
        for status in ["error: UDP destination lookup failed", "sent"] {
            assert!(store.update_forward_status(id, Some(status.into())).await);
        }
        assert_eq!(store.list().await.len() as u64, id.min(4));
    }
    assert!(!store.update_forward_status(1, Some("sent".into())).await);

    store.clear().await;
    assert!(store.list().await.is_empty());
}
