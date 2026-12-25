#[path = "support/bssmap_le_fixture.rs"]
mod bssmap_le_fixture;

const FIXTURE: &str = include_str!("vectors/bssmap_le/bssmap_le_vectors.ndjson");

#[test]
fn bssmap_le_fixture_has_the_recorded_c_observations() {
    let total: usize = bssmap_le_fixture::SECTIONS.iter().map(|(_, n, _)| n).sum();
    assert_eq!(bssmap_le_fixture::validate(FIXTURE).len(), total);
}

#[test]
fn bssmap_le_fixture_rejects_corruption() {
    bssmap_le_fixture::check_corruptions(FIXTURE);
}
