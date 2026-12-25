use serde::{Deserialize, Serialize};

use crate::gsmtap::{Channel, GsmtapPacket, MessageType, parse};

use super::config::Mode;

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct PacketRecord {
    pub id: u64,
    pub direction: &'static str,
    pub mode: Mode,
    pub timestamp_ms: u128,
    pub peer: String,
    pub source_address: Option<String>,
    pub destination: Option<String>,
    pub raw_hex: String,
    pub decoded: Option<DecodedPacket>,
    pub parse_error: Option<String>,
    pub forward_status: Option<String>,
    pub modified: bool,
    pub original_raw_hex: Option<String>,
    pub final_raw_hex: Option<String>,
    /// The C-recorded vector whose packet is exactly these bytes.
    pub reference_case: Option<String>,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct DecodedPacket {
    pub version: u8,
    pub header_length_words: u8,
    pub header_length_bytes: usize,
    pub message_type: u8,
    pub message_type_name: Option<&'static str>,
    pub timeslot: u8,
    pub arfcn: u16,
    pub signal_dbm: i8,
    pub snr_db: i8,
    pub frame_number: u32,
    pub subtype: u8,
    pub subtype_name: Option<String>,
    pub antenna_number: u8,
    pub sub_slot: u8,
    pub reserved: u8,
    pub extension_hex: String,
    pub payload_hex: String,
}

pub fn decoded_from_packet(packet: &GsmtapPacket<'_>) -> DecodedPacket {
    let h = packet.header();
    let message_type = MessageType::from(h.message_type());
    DecodedPacket {
        version: h.version(),
        header_length_words: h.header_length_words(),
        header_length_bytes: h.header_length(),
        message_type: h.message_type(),
        message_type_name: message_type.name(),
        timeslot: h.timeslot(),
        arfcn: h.arfcn(),
        signal_dbm: h.signal_dbm(),
        snr_db: h.snr_db(),
        frame_number: h.frame_number(),
        subtype: h.subtype(),
        subtype_name: subtype_name(message_type, h.subtype()),
        antenna_number: h.antenna_number(),
        sub_slot: h.sub_slot(),
        reserved: h.reserved(),
        extension_hex: hex(packet.extension()),
        payload_hex: hex(packet.payload()),
    }
}

/// Names a subtype. Only Um subtypes are channels; others have no known names.
fn subtype_name(message_type: MessageType, subtype: u8) -> Option<String> {
    let channel = Channel::from(subtype);
    (message_type == MessageType::UM && channel.name().is_some()).then(|| channel.to_string())
}

#[derive(Debug, Clone, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct EncodeSendRequest {
    pub version: u8,
    pub header_length_words: u8,
    pub message_type: u8,
    pub timeslot: u8,
    pub arfcn: u16,
    pub signal_dbm: i8,
    pub snr_db: i8,
    pub frame_number: u32,
    pub subtype: u8,
    pub antenna_number: u8,
    pub sub_slot: u8,
    pub reserved: u8,
    #[serde(default)]
    pub extension_hex: String,
    #[serde(default)]
    pub payload_hex: String,
}

#[derive(Debug, Clone, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct SendResponse {
    pub timestamp_ms: u128,
    pub destination: String,
    pub encoded_hex: String,
}

#[derive(Debug, Clone, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ForwardPacketsRequest {
    pub packet_ids: Vec<u64>,
}

#[derive(Debug, Clone, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct PacketForwardResult {
    pub packet_id: u64,
    pub status: String,
}

#[derive(Debug, Clone, Serialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub struct ForwardPacketsResponse {
    pub results: Vec<PacketForwardResult>,
}

/// Parses a datagram into a record that keeps either its fields or the parse error.
pub fn record_from_bytes(
    direction: &'static str,
    mode: Mode,
    peer: String,
    raw: &[u8],
) -> PacketRecord {
    let (decoded, parse_error) = match parse(raw) {
        Ok(packet) => (Some(decoded_from_packet(&packet)), None),
        Err(error) => (None, Some(error.to_string())),
    };
    PacketRecord {
        id: 0,
        direction,
        mode,
        timestamp_ms: now_ms(),
        source_address: Some(peer.clone()),
        peer,
        destination: None,
        raw_hex: hex(raw),
        decoded,
        parse_error,
        forward_status: None,
        modified: false,
        original_raw_hex: None,
        final_raw_hex: None,
        reference_case: None,
    }
}

pub fn hex(bytes: &[u8]) -> String {
    bytes
        .iter()
        .map(|byte| format!("{byte:02X}"))
        .collect::<Vec<_>>()
        .join(" ")
}

pub fn parse_hex(input: &str) -> Result<Vec<u8>, String> {
    let compact: String = input.chars().filter(|c| !c.is_ascii_whitespace()).collect();
    if !compact.is_ascii() {
        return Err("hex input must contain only ASCII characters".into());
    }
    if !compact.len().is_multiple_of(2) {
        return Err("hex input must contain complete bytes".into());
    }
    (0..compact.len())
        .step_by(2)
        .map(|index| {
            u8::from_str_radix(&compact[index..index + 2], 16)
                .map_err(|_| format!("invalid hex byte at offset {index}"))
        })
        .collect()
}

pub fn now_ms() -> u128 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .unwrap_or_default()
        .as_millis()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_known_um_subtypes_are_named() {
        let name = |message_type, subtype| subtype_name(message_type, subtype);
        assert_eq!(name(MessageType::UM, 3).as_deref(), Some("RACH"));
        assert_eq!(
            name(MessageType::UM, 0x88).as_deref(),
            Some("SDCCH/8 + ACCH")
        );
        assert_eq!(name(MessageType::UM, 200), None);
        assert_eq!(name(MessageType::SIM, 3), None);
    }

    #[test]
    fn parse_hex_accepts_spaced_and_compact_bytes() {
        assert_eq!(parse_hex("CA FE").unwrap(), [0xca, 0xfe]);
        assert_eq!(parse_hex("cafe").unwrap(), [0xca, 0xfe]);
    }

    #[test]
    fn parse_hex_rejects_malformed_and_non_ascii_input() {
        for input in ["C", "CG", "é", "AéB"] {
            assert!(parse_hex(input).is_err(), "{input:?} should be rejected");
        }
    }
}
