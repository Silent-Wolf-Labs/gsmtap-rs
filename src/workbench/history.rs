use std::collections::VecDeque;
use std::sync::atomic::{AtomicU64, Ordering};
use tokio::sync::{Mutex, broadcast};

use super::dto::PacketRecord;
use super::reference::ReferenceVectors;

const DEFAULT_MAX_HISTORY_BYTES: usize = 256 * 1024 * 1024;
const MAX_EVENT_CAPACITY: usize = 1_024;

/// Retained packets and their total size, kept under one lock so they agree.
struct History {
    packets: VecDeque<PacketRecord>,
    bytes: usize,
}

pub struct PacketStore {
    history: Mutex<History>,
    capacity: usize,
    max_bytes: usize,
    events: broadcast::Sender<PacketRecord>,
    next_id: AtomicU64,
    counters: RuntimeCounters,
    references: ReferenceVectors,
}

#[derive(Default)]
pub struct RuntimeCounters {
    received: AtomicU64,
    ingress_dropped: AtomicU64,
    history_dropped: AtomicU64,
    parse_failed: AtomicU64,
    forward_sent: AtomicU64,
    forward_failed: AtomicU64,
    ui_events_dropped: AtomicU64,
    capture_skipped: AtomicU64,
    reference_matched: AtomicU64,
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct RuntimeStats {
    pub received: u64,
    pub ingress_dropped: u64,
    pub history_dropped: u64,
    pub parse_failed: u64,
    pub forward_sent: u64,
    pub forward_failed: u64,
    pub ui_events_dropped: u64,
    pub capture_skipped: u64,
    pub reference_matched: u64,
}

impl RuntimeCounters {
    pub fn received(&self) {
        self.received.fetch_add(1, Ordering::Relaxed);
    }
    pub fn ingress_dropped(&self) {
        self.ingress_dropped.fetch_add(1, Ordering::Relaxed);
    }
    pub fn history_dropped(&self) {
        self.history_dropped.fetch_add(1, Ordering::Relaxed);
    }
    pub fn parse_failed(&self) {
        self.parse_failed.fetch_add(1, Ordering::Relaxed);
    }
    pub fn forward_sent(&self) {
        self.forward_sent.fetch_add(1, Ordering::Relaxed);
    }
    pub fn forward_failed(&self) {
        self.forward_failed.fetch_add(1, Ordering::Relaxed);
    }
    pub fn ui_events_dropped(&self, count: u64) {
        self.ui_events_dropped.fetch_add(count, Ordering::Relaxed);
    }
    pub fn capture_skipped(&self) {
        self.capture_skipped.fetch_add(1, Ordering::Relaxed);
    }
    pub fn reference_matched(&self) {
        self.reference_matched.fetch_add(1, Ordering::Relaxed);
    }
    pub fn snapshot(&self) -> RuntimeStats {
        RuntimeStats {
            received: self.received.load(Ordering::Relaxed),
            ingress_dropped: self.ingress_dropped.load(Ordering::Relaxed),
            history_dropped: self.history_dropped.load(Ordering::Relaxed),
            parse_failed: self.parse_failed.load(Ordering::Relaxed),
            forward_sent: self.forward_sent.load(Ordering::Relaxed),
            forward_failed: self.forward_failed.load(Ordering::Relaxed),
            ui_events_dropped: self.ui_events_dropped.load(Ordering::Relaxed),
            capture_skipped: self.capture_skipped.load(Ordering::Relaxed),
            reference_matched: self.reference_matched.load(Ordering::Relaxed),
        }
    }
}

impl PacketStore {
    #[cfg(test)]
    pub fn new(capacity: usize) -> Self {
        Self::with_references(capacity, ReferenceVectors::default())
    }

    pub fn with_references(capacity: usize, references: ReferenceVectors) -> Self {
        let (events, _) = broadcast::channel(capacity.clamp(1, MAX_EVENT_CAPACITY));
        Self {
            history: Mutex::new(History {
                packets: VecDeque::with_capacity(capacity.min(MAX_EVENT_CAPACITY)),
                bytes: 0,
            }),
            capacity: capacity.max(1),
            max_bytes: DEFAULT_MAX_HISTORY_BYTES,
            events,
            next_id: AtomicU64::new(1),
            counters: RuntimeCounters::default(),
            references,
        }
    }

    pub async fn record(&self, mut packet: PacketRecord) {
        packet.id = self.next_id.fetch_add(1, Ordering::Relaxed);
        let packet_bytes = packet_memory_bytes(&packet);
        let mut history = self.history.lock().await;
        while history.packets.len() >= self.capacity
            || (!history.packets.is_empty()
                && history.bytes.saturating_add(packet_bytes) > self.max_bytes)
        {
            if let Some(evicted) = history.packets.pop_front() {
                history.bytes -= packet_memory_bytes(&evicted);
            }
            self.counters.history_dropped();
        }
        history.bytes += packet_bytes;
        history.packets.push_back(packet.clone());
        drop(history);
        let _ = self.events.send(packet);
    }

    pub async fn get(&self, id: u64) -> Option<PacketRecord> {
        self.history
            .lock()
            .await
            .packets
            .iter()
            .find(|packet| packet.id == id)
            .cloned()
    }

    pub async fn update_forward_status(&self, id: u64, status: Option<String>) -> bool {
        let mut history = self.history.lock().await;
        let History { packets, bytes } = &mut *history;
        if let Some(packet) = packets.iter_mut().find(|packet| packet.id == id) {
            *bytes -= packet_memory_bytes(packet);
            packet.forward_status = status;
            *bytes += packet_memory_bytes(packet);
            let packet = packet.clone();
            drop(history);
            let _ = self.events.send(packet);
            true
        } else {
            false
        }
    }

    #[cfg(test)]
    pub async fn list(&self) -> Vec<PacketRecord> {
        self.history.lock().await.packets.iter().cloned().collect()
    }

    pub async fn list_recent(&self, limit: usize) -> Vec<PacketRecord> {
        let history = self.history.lock().await;
        let start = history.packets.len().saturating_sub(limit);
        history.packets.iter().skip(start).cloned().collect()
    }

    pub async fn clear(&self) {
        let mut history = self.history.lock().await;
        history.packets.clear();
        history.bytes = 0;
    }

    pub fn subscribe(&self) -> broadcast::Receiver<PacketRecord> {
        self.events.subscribe()
    }

    pub fn counters(&self) -> &RuntimeCounters {
        &self.counters
    }

    pub fn references(&self) -> &ReferenceVectors {
        &self.references
    }
}

fn packet_memory_bytes(packet: &PacketRecord) -> usize {
    let decoded_bytes = packet.decoded.as_ref().map_or(0, |decoded| {
        decoded.extension_hex.len()
            + decoded.payload_hex.len()
            + decoded.subtype_name.as_ref().map_or(0, String::len)
    });
    packet.raw_hex.len()
        + packet.peer.len()
        + packet.source_address.as_ref().map_or(0, String::len)
        + packet.destination.as_ref().map_or(0, String::len)
        + packet.parse_error.as_ref().map_or(0, String::len)
        + packet.forward_status.as_ref().map_or(0, String::len)
        + packet.original_raw_hex.as_ref().map_or(0, String::len)
        + packet.final_raw_hex.as_ref().map_or(0, String::len)
        + packet.reference_case.as_ref().map_or(0, String::len)
        + decoded_bytes
}
