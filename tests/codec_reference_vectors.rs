#[path = "support/codec_amr_fixture.rs"]
mod codec_amr_fixture;

const AMR_FIXTURE: &str = include_str!("vectors/codec/amr_vectors.ndjson");

#[test]
fn amr_fixture_has_the_recorded_c_observations() {
    codec_amr_fixture::validate(AMR_FIXTURE);
}

#[test]
fn amr_fixture_rejects_corruption() {
    codec_amr_fixture::check_corruptions(AMR_FIXTURE);
}
