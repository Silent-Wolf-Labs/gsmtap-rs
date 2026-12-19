#[path = "support/gsm0808_cell_id_fixture.rs"]
mod cell_id_fixture;
#[path = "support/gsm0808_channel_fixture.rs"]
mod channel_fixture;
#[path = "support/gsm0808_message_fixture.rs"]
mod message_fixture;
#[path = "support/gsm0808_protocol_fixture.rs"]
mod protocol_fixture;

const CELL_ID: &str = include_str!("vectors/gsm0808/cell_id_vectors.ndjson");
const CHANNEL: &str = include_str!("vectors/gsm0808/channel_vectors.ndjson");
const GROUP_CALL: &str = include_str!("vectors/gsm0808/group_call_vectors.ndjson");
const HANDOVER: &str = include_str!("vectors/gsm0808/handover_vectors.ndjson");
const LOCATION: &str = include_str!("vectors/gsm0808/location_vectors.ndjson");
const MESSAGE: &str = include_str!("vectors/gsm0808/message_vectors.ndjson");
const PROTOCOL: &str = include_str!("vectors/gsm0808/protocol_vectors.ndjson");

#[test]
fn protocol_fixture_has_the_recorded_c_observations() {
    let total: usize = protocol_fixture::SECTIONS.iter().map(|(_, n)| n).sum();
    assert_eq!(protocol_fixture::validate(PROTOCOL).len(), total);
}

#[test]
fn protocol_fixture_rejects_corruption() {
    protocol_fixture::check_corruptions(PROTOCOL);
}

#[test]
fn cell_id_fixture_has_the_recorded_c_observations() {
    let total: usize = cell_id_fixture::SECTIONS.iter().map(|(_, n)| n).sum();
    assert_eq!(cell_id_fixture::validate(CELL_ID).len(), total);
}

#[test]
fn cell_id_fixture_rejects_corruption() {
    cell_id_fixture::check_corruptions(CELL_ID);
}

#[test]
fn channel_fixture_has_the_recorded_c_observations() {
    let total: usize = channel_fixture::SECTIONS.iter().map(|(_, n)| n).sum();
    assert_eq!(channel_fixture::validate(CHANNEL).len(), total);
}

#[test]
fn channel_fixture_rejects_corruption() {
    channel_fixture::check_corruptions(CHANNEL);
}

#[test]
fn message_fixtures_have_the_recorded_c_observations() {
    for (fixture, text) in [
        (message_fixture::MESSAGES, MESSAGE),
        (message_fixture::HANDOVER, HANDOVER),
        (message_fixture::GROUP_CALL, GROUP_CALL),
        (message_fixture::LOCATION, LOCATION),
    ] {
        let total: usize = fixture.sections.iter().map(|(_, n, _)| n).sum();
        assert_eq!(fixture.validate(text).len(), total);
    }
}

#[test]
fn message_fixtures_reject_corruption() {
    message_fixture::MESSAGES.check_corruptions(MESSAGE);
    message_fixture::HANDOVER.check_corruptions(HANDOVER);
    message_fixture::GROUP_CALL.check_corruptions(GROUP_CALL);
    message_fixture::LOCATION.check_corruptions(LOCATION);
}
