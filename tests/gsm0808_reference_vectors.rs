#[path = "support/gsm0808_protocol_fixture.rs"]
mod protocol_fixture;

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
