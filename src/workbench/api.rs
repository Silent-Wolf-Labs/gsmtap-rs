use std::{net::SocketAddr, sync::Arc};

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
        PacketForwardResult, PacketRecord, SendResponse, decoded_from_packet, hex, now_ms,
        parse_hex, record_from_bytes,
    },
    forward,
    history::{PacketStore, RuntimeStats},
    runtime::RuntimeHandle,
};

/// A status and the message shown to the user.
type ApiError = (StatusCode, String);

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
) -> Result<Json<ListenResponse>, ApiError> {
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
        .map_err(runtime_error)?;
    Ok(Json(ListenResponse {
        listen_address: listen_address.to_string(),
    }))
}

pub async fn change_mode(
    State(state): State<AppState>,
    Json(request): Json<ModeRequest>,
) -> Result<Json<ModeResponse>, ApiError> {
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
        .map_err(runtime_error)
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
) -> Result<Json<ForwardPacketsResponse>, ApiError> {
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

    let address = forward::resolve(&destination).await;
    let mut results = Vec::with_capacity(request.packet_ids.len());
    for id in request.packet_ids {
        let status = match state.store.get(id).await {
            Some(packet) => forward_packet(&state, &packet, &address).await,
            None => "not found".into(),
        };
        results.push(PacketForwardResult {
            packet_id: id,
            status,
        });
    }

    Ok(Json(ForwardPacketsResponse { results }))
}

/// Sends a packet's original bytes, then records and returns the outcome.
async fn forward_packet(
    state: &AppState,
    packet: &PacketRecord,
    address: &Result<SocketAddr, String>,
) -> String {
    let result = match (parse_hex(&packet.raw_hex), address) {
        (Ok(bytes), Ok(address)) => forward::send(&state.sender, &bytes, *address).await,
        (Err(error), _) => Err(error),
        (_, Err(error)) => Err(error.clone()),
    };
    match result {
        Ok(()) => state.store.counters().forward_sent(),
        Err(_) => state.store.counters().forward_failed(),
    }
    let status = forward::status(&result);
    state
        .store
        .update_forward_status(packet.id, Some(status.clone()))
        .await;
    status
}

pub async fn encode_send(
    State(state): State<AppState>,
    Json(request): Json<EncodeSendRequest>,
) -> Result<Json<SendResponse>, ApiError> {
    require_modify(&state).await?;
    send_record(&state, encode_request(&request)?, None, true).await
}

pub async fn replay(
    State(state): State<AppState>,
    Path(id): Path<u64>,
) -> Result<Json<SendResponse>, ApiError> {
    require_modify(&state).await?;
    let packet = find_packet(&state, id).await?;
    let bytes = parse_hex(&packet.raw_hex).map_err(bad_request)?;
    send_record(&state, bytes, Some(packet.raw_hex), false).await
}

pub async fn modify_send(
    State(state): State<AppState>,
    Path(id): Path<u64>,
    Json(request): Json<EncodeSendRequest>,
) -> Result<Json<SendResponse>, ApiError> {
    require_modify(&state).await?;
    let packet = find_packet(&state, id).await?;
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
) -> Result<Json<ModifyPreview>, ApiError> {
    require_modify(&state).await?;
    let packet = find_packet(&state, id).await?;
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

fn encode_request(request: &EncodeSendRequest) -> Result<Vec<u8>, ApiError> {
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
) -> Result<Json<SendResponse>, ApiError> {
    let destination = state
        .runtime
        .forward()
        .await
        .ok_or_else(|| bad_request("a forward endpoint is required"))?;
    let mut record = record_from_bytes("TX", Mode::Modify, "workbench".into(), &bytes);
    record.destination = Some(destination.clone());
    record.source_address = state
        .sender
        .local_addr()
        .ok()
        .map(|address| address.to_string());
    record.modified = modified;
    record.original_raw_hex = original;
    record.final_raw_hex = Some(hex(&bytes));
    let result = match forward::resolve(&destination).await {
        Ok(address) => forward::send(&state.sender, &bytes, address)
            .await
            .map(|()| address),
        Err(error) => Err(error),
    };
    record.forward_status = Some(forward::status(&result));
    state.store.record(record).await;
    let destination = result.map_err(|error| (StatusCode::BAD_GATEWAY, error))?;
    Ok(Json(SendResponse {
        timestamp_ms: now_ms(),
        destination: destination.to_string(),
        encoded_hex: hex(&bytes),
    }))
}

async fn find_packet(state: &AppState, id: u64) -> Result<PacketRecord, ApiError> {
    state
        .store
        .get(id)
        .await
        .ok_or((StatusCode::NOT_FOUND, "packet not found".into()))
}

fn runtime_error(error: std::io::Error) -> ApiError {
    let status = if error.kind() == std::io::ErrorKind::InvalidInput {
        StatusCode::BAD_REQUEST
    } else {
        StatusCode::INTERNAL_SERVER_ERROR
    };
    (status, error.to_string())
}

fn bad_request(error: impl ToString) -> ApiError {
    (StatusCode::BAD_REQUEST, error.to_string())
}

async fn require_modify(state: &AppState) -> Result<(), ApiError> {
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
