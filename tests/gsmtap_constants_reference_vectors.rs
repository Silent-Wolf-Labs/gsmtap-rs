#[path = "support/gsmtap_constants_fixture.rs"]
mod fixture;

use gsmtap_rs::gsmtap::{Channel, GSMTAP_UDP_PORT, GSMTAP_VERSION, MessageType};

const FIXTURE: &str = include_str!("vectors/gsmtap_constants/gsmtap_constants.ndjson");

#[test]
fn gsmtap_constants_fixture_has_the_recorded_c_observations() {
    assert_eq!(fixture::validate(FIXTURE).len(), fixture::CONSTANT_COUNT);
}

#[test]
fn gsmtap_constants_fixture_rejects_corruption() {
    fixture::check_corruptions(FIXTURE);
}

#[test]
fn rust_constants_match_c() {
    let rust: Vec<(&str, u16)> = vec![
        ("GSMTAP_VERSION", GSMTAP_VERSION.into()),
        ("GSMTAP_UDP_PORT", GSMTAP_UDP_PORT),
        ("GSMTAP_TYPE_UM", u8::from(MessageType::UM).into()),
        ("GSMTAP_TYPE_ABIS", u8::from(MessageType::ABIS).into()),
        (
            "GSMTAP_TYPE_UM_BURST",
            u8::from(MessageType::UM_BURST).into(),
        ),
        ("GSMTAP_TYPE_SIM", u8::from(MessageType::SIM).into()),
        (
            "GSMTAP_TYPE_TETRA_I1",
            u8::from(MessageType::TETRA_I1).into(),
        ),
        (
            "GSMTAP_TYPE_TETRA_I1_BURST",
            u8::from(MessageType::TETRA_I1_BURST).into(),
        ),
        (
            "GSMTAP_TYPE_WMX_BURST",
            u8::from(MessageType::WMX_BURST).into(),
        ),
        ("GSMTAP_TYPE_GB_LLC", u8::from(MessageType::GB_LLC).into()),
        (
            "GSMTAP_TYPE_GB_SNDCP",
            u8::from(MessageType::GB_SNDCP).into(),
        ),
        ("GSMTAP_TYPE_GMR1_UM", u8::from(MessageType::GMR1_UM).into()),
        (
            "GSMTAP_TYPE_UMTS_RLC_MAC",
            u8::from(MessageType::UMTS_RLC_MAC).into(),
        ),
        (
            "GSMTAP_TYPE_UMTS_RRC",
            u8::from(MessageType::UMTS_RRC).into(),
        ),
        ("GSMTAP_TYPE_LTE_RRC", u8::from(MessageType::LTE_RRC).into()),
        ("GSMTAP_TYPE_LTE_MAC", u8::from(MessageType::LTE_MAC).into()),
        (
            "GSMTAP_TYPE_LTE_MAC_FRAMED",
            u8::from(MessageType::LTE_MAC_FRAMED).into(),
        ),
        (
            "GSMTAP_TYPE_OSMOCORE_LOG",
            u8::from(MessageType::OSMOCORE_LOG).into(),
        ),
        ("GSMTAP_TYPE_QC_DIAG", u8::from(MessageType::QC_DIAG).into()),
        ("GSMTAP_TYPE_LTE_NAS", u8::from(MessageType::LTE_NAS).into()),
        ("GSMTAP_TYPE_E1T1", u8::from(MessageType::E1T1).into()),
        ("GSMTAP_TYPE_GSM_RLP", u8::from(MessageType::GSM_RLP).into()),
        ("GSMTAP_CHANNEL_UNKNOWN", u8::from(Channel::UNKNOWN).into()),
        ("GSMTAP_CHANNEL_BCCH", u8::from(Channel::BCCH).into()),
        ("GSMTAP_CHANNEL_CCCH", u8::from(Channel::CCCH).into()),
        ("GSMTAP_CHANNEL_RACH", u8::from(Channel::RACH).into()),
        ("GSMTAP_CHANNEL_AGCH", u8::from(Channel::AGCH).into()),
        ("GSMTAP_CHANNEL_PCH", u8::from(Channel::PCH).into()),
        ("GSMTAP_CHANNEL_SDCCH", u8::from(Channel::SDCCH).into()),
        ("GSMTAP_CHANNEL_SDCCH4", u8::from(Channel::SDCCH4).into()),
        ("GSMTAP_CHANNEL_SDCCH8", u8::from(Channel::SDCCH8).into()),
        ("GSMTAP_CHANNEL_FACCH_F", u8::from(Channel::FACCH_F).into()),
        ("GSMTAP_CHANNEL_FACCH_H", u8::from(Channel::FACCH_H).into()),
        ("GSMTAP_CHANNEL_PACCH", u8::from(Channel::PACCH).into()),
        ("GSMTAP_CHANNEL_CBCH52", u8::from(Channel::CBCH52).into()),
        ("GSMTAP_CHANNEL_PDTCH", u8::from(Channel::PDTCH).into()),
        ("GSMTAP_CHANNEL_PDCH", u8::from(Channel::PDCH).into()),
        ("GSMTAP_CHANNEL_PTCCH", u8::from(Channel::PTCCH).into()),
        ("GSMTAP_CHANNEL_CBCH51", u8::from(Channel::CBCH51).into()),
        ("GSMTAP_CHANNEL_VOICE_F", u8::from(Channel::VOICE_F).into()),
        ("GSMTAP_CHANNEL_VOICE_H", u8::from(Channel::VOICE_H).into()),
        ("GSMTAP_CHANNEL_TCH_F", u8::from(Channel::TCH_F).into()),
        ("GSMTAP_CHANNEL_TCH_H", u8::from(Channel::TCH_H).into()),
        ("GSMTAP_CHANNEL_ACCH", u8::from(Channel::ACCH).into()),
    ];
    let c = fixture::validate(FIXTURE);
    let c: Vec<_> = c
        .iter()
        .map(|(name, value)| (name.as_str(), *value))
        .collect();
    assert_eq!(rust, c);
}
