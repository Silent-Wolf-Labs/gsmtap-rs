#[allow(dead_code)]
#[path = "support/fsm_fixture.rs"]
mod fsm_fixture;
const TEXT: &str = include_str!("vectors/fsm_shared/fsm_shared_vectors.tsv");
const REFERENCE: &str = include_str!("vectors/fsm_shared/fsm_shared_provenance.json");
const GENERATOR: &str = include_str!("vectors/fsm_shared/fsm_shared_generator_provenance.json");
const DIAGNOSTICS: &str = include_str!("vectors/fsm_shared/fsm_shared_diagnostics.json");
const SPEC: fsm_fixture::Evidence = fsm_fixture::Evidence {
    text_hash: 0xe9929a68106755e4,
    reference_hash: 0x75a9db633300a720,
    reference_sha: "68ab23dbf8028937daf73590064b6f9096164b87b9779f8cd2a2cbe0a1760925",
    generator_hash: 0x2b0ddfe2b7375c83,
    generator_sha: "ed22cfa6f6fed9478ac2781a807aa11ef229ac067631fc90d66bd65c0d9f07d3",
    diagnostics_hash: 0x8c279d1972c950c3,
    records: 443,
    scenarios: 21,
    fields: 43,
    probes: 0,
};
#[test]
fn evidence_integrity_and_corruptions() {
    fsm_fixture::validate(SPEC, TEXT, REFERENCE, GENERATOR, DIAGNOSTICS);
    fsm_fixture::corruptions(SPEC, TEXT, REFERENCE, GENERATOR, DIAGNOSTICS);
}
