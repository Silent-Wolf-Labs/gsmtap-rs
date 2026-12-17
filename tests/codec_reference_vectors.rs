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

#[path = "support/codec_sid_fixture.rs"]
mod codec_sid_fixture;

const SID_FIXTURE: &str = include_str!("vectors/codec/sid_vectors.ndjson");

#[test]
fn sid_fixture_has_the_recorded_c_observations() {
    codec_sid_fixture::validate(SID_FIXTURE);
}

#[test]
fn sid_fixture_rejects_corruption() {
    codec_sid_fixture::check_corruptions(SID_FIXTURE);
}

#[path = "support/codec_ecu_fixture.rs"]
mod codec_ecu_fixture;

const ECU_FIXTURE: &str = include_str!("vectors/codec/ecu_vectors.ndjson");

#[test]
fn ecu_fixture_has_the_recorded_c_observations() {
    codec_ecu_fixture::validate(ECU_FIXTURE);
}

#[test]
fn ecu_fixture_rejects_corruption() {
    codec_ecu_fixture::check_corruptions(ECU_FIXTURE);
}
