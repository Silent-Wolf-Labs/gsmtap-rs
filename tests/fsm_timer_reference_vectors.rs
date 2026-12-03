#[allow(dead_code)]
#[path = "support/fsm_fixture.rs"]
mod fsm_fixture;
const TEXT: &str = include_str!("vectors/fsm_timer/fsm_timer_vectors.tsv");
const REFERENCE: &str = include_str!("vectors/fsm_timer/fsm_timer_provenance.json");
const GENERATOR: &str = include_str!("vectors/fsm_timer/fsm_timer_generator_provenance.json");
const DIAGNOSTICS: &str = include_str!("vectors/fsm_timer/fsm_timer_diagnostics.json");
const SPEC: fsm_fixture::Evidence = fsm_fixture::Evidence {
    text_hash: 0x8ccd20e2b911000a,
    reference_hash: 0x75a9db633300a720,
    reference_sha: "68ab23dbf8028937daf73590064b6f9096164b87b9779f8cd2a2cbe0a1760925",
    generator_hash: 0x359d96c1de991e34,
    generator_sha: "1c8d8501bdb1adccdb383f211459ce9cc992bbcc9c3d807e9f86ff33e31be79d",
    diagnostics_hash: 0xed006ef3eb2d019f,
    records: 9369,
    scenarios: 1080,
    fields: 20,
    probes: 5,
};
#[test]
fn evidence_integrity_and_corruptions() {
    fsm_fixture::validate(SPEC, TEXT, REFERENCE, GENERATOR, DIAGNOSTICS);
    fsm_fixture::corruptions(SPEC, TEXT, REFERENCE, GENERATOR, DIAGNOSTICS);
}
