use std::sync::Arc;

use axum::{
    Json,
    extract::{Path, Query, State},
    http::StatusCode,
    response::sse::{Event, KeepAlive, Sse},
};
use tokio_stream::{
    StreamExt,
    wrappers::{BroadcastStream, errors::BroadcastStreamRecvError},
};

use crate::gsmtap::{GSMTAP_VERSION, GsmtapEncodeInput, GsmtapHeader, ParseError};

use super::{
    capture::CaptureControl,
    config::{Config, Mode},
    dto::{
        DecodedPacket, EncodeSendRequest, ForwardPacketsRequest, ForwardPacketsResponse,
        PacketForwardResult, PacketRecord, SendResponse, decoded_from_packet, from_decoded,
        from_error, hex, parse_hex,
    },
    history::{PacketStore, RuntimeStats},
    runtime::RuntimeHandle,
};

#[derive(Clone)]
pub struct AppState {
    pub config: Config,
    pub store: Arc<PacketStore>,
    pub sender: Arc<tokio::net::UdpSocket>,
    pub capture: CaptureControl,
    pub runtime: RuntimeHandle,
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct StatusResponse {
    pub gsmtap_listen: String,
    pub mode: Mode,
    pub gsmtap_forward: Option<String>,
    pub http_listen: String,
    pub receive_state: &'static str,
    pub capture_paused: bool,
    pub stats: RuntimeStats,
    pub conversion_tools: &'static [&'static str],
    /// Number of recorded packets that received traffic is matched against.
    pub reference_vectors: usize,
}

/// No conversion panels are served; the empty list keeps the status shape stable.
const CONVERSION_TOOLS: &[&str] = &[];

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ModeRequest {
    pub mode: Mode,
    pub forward_address: Option<String>,
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ModeResponse {
    pub mode: Mode,
    pub forward_address: Option<String>,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ListenRequest {
    pub listen_address: String,
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ListenResponse {
    pub listen_address: String,
}

#[derive(serde::Deserialize)]
pub struct PacketQuery {
    pub limit: Option<usize>,
}

const DEFAULT_PACKET_LIMIT: usize = 500;
const MAX_PACKET_LIMIT: usize = 1_000;

pub async fn status(State(state): State<AppState>) -> Json<StatusResponse> {
    let mode = state.runtime.mode().await;
    let gsmtap_forward = state.runtime.forward().await;
    let gsmtap_listen = state.runtime.listen_address().await;
    Json(StatusResponse {
        gsmtap_listen: gsmtap_listen.to_string(),
        mode,
        gsmtap_forward,
        http_listen: state.config.http_listen.to_string(),
        receive_state: "listening",
        capture_paused: state.capture.is_paused(),
        stats: state.store.counters().snapshot(),
        conversion_tools: CONVERSION_TOOLS,
        reference_vectors: state.store.references().len(),
    })
}

pub async fn change_listen_address(
    State(state): State<AppState>,
    Json(request): Json<ListenRequest>,
) -> Result<Json<ListenResponse>, (StatusCode, String)> {
    let listen_address = request.listen_address.parse().map_err(|_| {
        (
            StatusCode::BAD_REQUEST,
            "listen address must be an IPv4 address followed by a port".to_string(),
        )
    })?;
    let listen_address = state
        .runtime
        .change_listen_address(listen_address)
        .await
        .map_err(|error| {
            let status = if error.kind() == std::io::ErrorKind::InvalidInput {
                StatusCode::BAD_REQUEST
            } else {
                StatusCode::INTERNAL_SERVER_ERROR
            };
            (status, error.to_string())
        })?;
    Ok(Json(ListenResponse {
        listen_address: listen_address.to_string(),
    }))
}

pub async fn change_mode(
    State(state): State<AppState>,
    Json(request): Json<ModeRequest>,
) -> Result<Json<ModeResponse>, (StatusCode, String)> {
    state
        .runtime
        .change_mode(request.mode, request.forward_address)
        .await
        .map(|(mode, forward_address)| {
            Json(ModeResponse {
                mode,
                forward_address,
            })
        })
        .map_err(|error| {
            let status = if error.kind() == std::io::ErrorKind::InvalidInput {
                StatusCode::BAD_REQUEST
            } else {
                StatusCode::INTERNAL_SERVER_ERROR
            };
            (status, error.to_string())
        })
}

#[derive(serde::Deserialize)]
pub struct CaptureRequest {
    pub paused: bool,
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct CaptureResponse {
    pub capture_paused: bool,
}

pub async fn set_capture(
    State(state): State<AppState>,
    Json(request): Json<CaptureRequest>,
) -> Json<CaptureResponse> {
    state.capture.set_paused(request.paused);
    Json(CaptureResponse {
        capture_paused: request.paused,
    })
}

pub async fn packets(
    State(state): State<AppState>,
    Query(query): Query<PacketQuery>,
) -> Json<Vec<PacketRecord>> {
    let limit = query
        .limit
        .unwrap_or(DEFAULT_PACKET_LIMIT)
        .min(MAX_PACKET_LIMIT);
    Json(state.store.list_recent(limit).await)
}

pub async fn clear_packets(State(state): State<AppState>) -> StatusCode {
    state.store.clear().await;
    StatusCode::NO_CONTENT
}

pub const MAX_FORWARD_BATCH_SIZE: usize = 1_000;

pub async fn forward_packets(
    State(state): State<AppState>,
    Json(request): Json<ForwardPacketsRequest>,
) -> Result<Json<ForwardPacketsResponse>, (StatusCode, String)> {
    if state.runtime.mode().await != Mode::Relay {
        return Err((
            StatusCode::FORBIDDEN,
            "packet forwarding is available only in relay mode".into(),
        ));
    }
    if request.packet_ids.is_empty() {
        return Err(bad_request("packetIds must not be empty"));
    }
    if request.packet_ids.len() > MAX_FORWARD_BATCH_SIZE {
        return Err(bad_request(
            "batch size exceeds maximum allowed limit of 1000",
        ));
    }
    let mut seen = std::collections::HashSet::new();
    for &id in &request.packet_ids {
        if !seen.insert(id) {
            return Err(bad_request(format!("duplicate packet id: {id}")));
        }
    }

    let destination = state.runtime.forward().await.ok_or_else(|| {
        (
            StatusCode::BAD_REQUEST,
            "a forward endpoint is required".into(),
        )
    })?;

    let resolved_destination = match tokio::net::lookup_host(&destination).await {
        Ok(mut addresses) => match addresses.find(std::net::SocketAddr::is_ipv4) {
            Some(address) => Ok(address),
            None => Err("UDP destination resolved to no IPv4 addresses".to_string()),
        },
        Err(error) => Err(format!("UDP destination lookup failed: {error}")),
    };

    let mut results = Vec::with_capacity(request.packet_ids.len());
    for id in request.packet_ids {
        let packet = state.store.get(id).await;
        let Some(packet) = packet else {
            results.push(PacketForwardResult {
                packet_id: id,
                status: "not found".into(),
            });
            continue;
        };

        let bytes = match parse_hex(&packet.raw_hex) {
            Ok(bytes) => bytes,
            Err(error) => {
                let status = format!("error: {error}");
                state
                    .store
                    .update_forward_status(id, Some(status.clone()))
                    .await;
                state.store.counters().forward_failed();
                results.push(PacketForwardResult {
                    packet_id: id,
                    status,
                });
                continue;
            }
        };

        match &resolved_destination {
            Ok(addr) => match state.sender.send_to(&bytes, *addr).await {
                Ok(_) => {
                    let status = "sent".to_string();
                    state
                        .store
                        .update_forward_status(id, Some(status.clone()))
                        .await;
                    state.store.counters().forward_sent();
                    results.push(PacketForwardResult {
                        packet_id: id,
                        status,
                    });
                }
                Err(error) => {
                    let status = format!("error: UDP send failed: {error}");
                    state
                        .store
                        .update_forward_status(id, Some(status.clone()))
                        .await;
                    state.store.counters().forward_failed();
                    results.push(PacketForwardResult {
                        packet_id: id,
                        status,
                    });
                }
            },
            Err(lookup_err) => {
                let status = format!("error: {lookup_err}");
                state
                    .store
                    .update_forward_status(id, Some(status.clone()))
                    .await;
                state.store.counters().forward_failed();
                results.push(PacketForwardResult {
                    packet_id: id,
                    status,
                });
            }
        }
    }

    Ok(Json(ForwardPacketsResponse { results }))
}

pub async fn encode_send(
    State(state): State<AppState>,
    Json(request): Json<EncodeSendRequest>,
) -> Result<Json<SendResponse>, (StatusCode, String)> {
    require_modify(&state).await?;
    send_record(&state, encode_request(&request)?, None, true).await
}

pub async fn replay(
    State(state): State<AppState>,
    Path(id): Path<u64>,
) -> Result<Json<SendResponse>, (StatusCode, String)> {
    require_modify(&state).await?;
    let packet = state
        .store
        .get(id)
        .await
        .ok_or((StatusCode::NOT_FOUND, "packet not found".into()))?;
    let bytes = parse_hex(&packet.raw_hex).map_err(bad_request)?;
    send_record(&state, bytes, Some(packet.raw_hex), false).await
}

pub async fn modify_send(
    State(state): State<AppState>,
    Path(id): Path<u64>,
    Json(request): Json<EncodeSendRequest>,
) -> Result<Json<SendResponse>, (StatusCode, String)> {
    require_modify(&state).await?;
    let packet = state
        .store
        .get(id)
        .await
        .ok_or((StatusCode::NOT_FOUND, "packet not found".into()))?;
    if packet.decoded.is_none() {
        return Err(bad_request(
            "only successfully decoded packets can be modified",
        ));
    }
    let original = packet.raw_hex.clone();
    let bytes = encode_request(&request)?;
    send_record(&state, bytes, Some(original), true).await
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct ModifyPreview {
    pub packet_id: u64,
    pub original_hex: String,
    pub modified_hex: String,
    pub original_decoded: DecodedPacket,
    pub modified_decoded: DecodedPacket,
    pub field_changes: Vec<FieldChange>,
}

#[derive(serde::Serialize)]
#[serde(rename_all = "camelCase")]
pub struct FieldChange {
    pub field: &'static str,
    pub original: String,
    pub modified: String,
}

pub async fn modify_preview(
    State(state): State<AppState>,
    Path(id): Path<u64>,
    Json(request): Json<EncodeSendRequest>,
) -> Result<Json<ModifyPreview>, (StatusCode, String)> {
    require_modify(&state).await?;
    let packet = state
        .store
        .get(id)
        .await
        .ok_or((StatusCode::NOT_FOUND, "packet not found".into()))?;
    let original = packet
        .decoded
        .as_ref()
        .ok_or_else(|| bad_request("only successfully decoded packets can be modified"))?;
    let encoded = encode_request(&request)?;
    let modified = crate::gsmtap::parse(&encoded)
        .map_err(|error| (StatusCode::INTERNAL_SERVER_ERROR, error.to_string()))?;
    let modified_decoded = decoded_from_packet(&modified);
    let mut changes = Vec::new();
    let header = modified.header();
    push_change(&mut changes, "version", original.version, header.version());
    push_change(
        &mut changes,
        "headerLengthWords",
        original.header_length_words,
        header.header_length_words(),
    );
    push_change(
        &mut changes,
        "messageType",
        original.message_type,
        header.message_type(),
    );
    push_change(
        &mut changes,
        "timeslot",
        original.timeslot,
        header.timeslot(),
    );
    push_change(&mut changes, "arfcn", original.arfcn, header.arfcn());
    push_change(
        &mut changes,
        "signalDbm",
        original.signal_dbm,
        header.signal_dbm(),
    );
    push_change(&mut changes, "snrDb", original.snr_db, header.snr_db());
    push_change(
        &mut changes,
        "frameNumber",
        original.frame_number,
        header.frame_number(),
    );
    push_change(&mut changes, "subtype", original.subtype, header.subtype());
    push_change(
        &mut changes,
        "antennaNumber",
        original.antenna_number,
        header.antenna_number(),
    );
    push_change(
        &mut changes,
        "subSlot",
        original.sub_slot,
        header.sub_slot(),
    );
    push_change(
        &mut changes,
        "reserved",
        original.reserved,
        header.reserved(),
    );
    push_change(
        &mut changes,
        "extensionHex",
        &original.extension_hex,
        &hex(modified.extension()),
    );
    push_change(
        &mut changes,
        "payloadHex",
        &original.payload_hex,
        &hex(modified.payload()),
    );
    Ok(Json(ModifyPreview {
        packet_id: id,
        original_hex: packet.raw_hex,
        modified_hex: hex(&encoded),
        original_decoded: original.clone(),
        modified_decoded,
        field_changes: changes,
    }))
}

fn push_change<T: ToString + PartialEq>(
    changes: &mut Vec<FieldChange>,
    field: &'static str,
    original: T,
    modified: T,
) {
    if original != modified {
        changes.push(FieldChange {
            field,
            original: original.to_string(),
            modified: modified.to_string(),
        });
    }
}

fn encode_request(request: &EncodeSendRequest) -> Result<Vec<u8>, (StatusCode, String)> {
    if request.version != GSMTAP_VERSION {
        return Err(bad_request(ParseError::UnsupportedVersion {
            version: request.version,
        }));
    }
    let extension = parse_hex(&request.extension_hex).map_err(bad_request)?;
    let payload = parse_hex(&request.payload_hex).map_err(bad_request)?;
    GsmtapEncodeInput::new(
        GsmtapHeader::new(
            request.version,
            request.header_length_words,
            request.message_type,
            request.timeslot,
            request.arfcn,
            request.signal_dbm,
            request.snr_db,
            request.frame_number,
            request.subtype,
            request.antenna_number,
            request.sub_slot,
            request.reserved,
        ),
        &extension,
        &payload,
    )
    .map(|input| input.encode())
    .map_err(|error| bad_request(error.to_string()))
}

async fn send_record(
    state: &AppState,
    bytes: Vec<u8>,
    original: Option<String>,
    modified: bool,
) -> Result<Json<SendResponse>, (StatusCode, String)> {
    let destination = state
        .runtime
        .forward()
        .await
        .ok_or_else(|| bad_request("a forward endpoint is required"))?;
    let mut record = match crate::gsmtap::parse(&bytes) {
        Ok(packet) => from_decoded("TX", Mode::Modify, "workbench".into(), &bytes, &packet),
        Err(error) => from_error(
            "TX",
            Mode::Modify,
            "workbench".into(),
            &bytes,
            error.to_string(),
        ),
    };
    record.destination = Some(destination.clone());
    record.source_address = state
        .sender
        .local_addr()
        .ok()
        .map(|address| address.to_string());
    record.modified = modified;
    record.original_raw_hex = original;
    record.final_raw_hex = Some(hex(&bytes));
    let destination = match tokio::net::lookup_host(&destination).await {
        Ok(mut addresses) => match addresses.find(std::net::SocketAddr::is_ipv4) {
            Some(address) => address,
            None => {
                let message = "UDP destination resolved to no IPv4 addresses".to_string();
                record.forward_status = Some(format!("error: {message}"));
                state.store.record(record).await;
                return Err((StatusCode::BAD_GATEWAY, message));
            }
        },
        Err(error) => {
            let message = format!("UDP destination lookup failed: {error}");
            record.forward_status = Some(format!("error: {message}"));
            state.store.record(record).await;
            return Err((StatusCode::BAD_GATEWAY, message));
        }
    };
    if let Err(error) = state.sender.send_to(&bytes, destination).await {
        record.forward_status = Some(format!("error: {error}"));
        state.store.record(record).await;
        return Err((StatusCode::BAD_GATEWAY, format!("UDP send failed: {error}")));
    }
    record.forward_status = Some("sent".into());
    state.store.record(record).await;
    Ok(Json(SendResponse {
        timestamp_ms: std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .unwrap_or_default()
            .as_millis(),
        destination: destination.to_string(),
        encoded_hex: hex(&bytes),
    }))
}

fn bad_request(error: impl ToString) -> (StatusCode, String) {
    (StatusCode::BAD_REQUEST, error.to_string())
}

async fn require_modify(state: &AppState) -> Result<(), (StatusCode, String)> {
    if state.runtime.mode().await == Mode::Modify {
        Ok(())
    } else {
        Err((
            StatusCode::FORBIDDEN,
            "packet replay and transmission are available only in modify mode".into(),
        ))
    }
}

pub async fn events(
    State(state): State<AppState>,
) -> Sse<impl tokio_stream::Stream<Item = Result<Event, axum::Error>>> {
    let store = state.store.clone();
    let stream = BroadcastStream::new(state.store.subscribe())
        .filter_map(move |packet| match packet {
            Ok(packet) => Some(packet),
            Err(BroadcastStreamRecvError::Lagged(count)) => {
                store.counters().ui_events_dropped(count);
                None
            }
        })
        .map(|packet| {
            Ok(Event::default()
                .json_data(packet)
                .expect("packet DTO is serializable"))
        });
    Sse::new(stream).keep_alive(KeepAlive::default())
}
