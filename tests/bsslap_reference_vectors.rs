#[path = "support/bsslap_fixture.rs"]
mod bsslap_fixture;

const FIXTURE: &str = include_str!("vectors/bsslap/bsslap_vectors.ndjson");

#[test]
fn bsslap_fixture_has_the_recorded_c_observations() {
    let total: usize = bsslap_fixture::SECTIONS.iter().map(|(_, n, _)| n).sum();
    assert_eq!(bsslap_fixture::validate(FIXTURE).len(), total);
}

#[test]
fn bsslap_fixture_rejects_corruption() {
    bsslap_fixture::check_corruptions(FIXTURE);
}
