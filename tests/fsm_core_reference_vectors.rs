#[allow(dead_code)]
#[path = "support/fsm_fixture.rs"]
mod fsm_fixture;
const TEXT: &str = include_str!("vectors/fsm_core/fsm_core_vectors.tsv");
const REFERENCE: &str = include_str!("vectors/fsm_core/fsm_core_provenance.json");
const GENERATOR: &str = include_str!("vectors/fsm_core/fsm_core_generator_provenance.json");
const DIAGNOSTICS: &str = include_str!("vectors/fsm_core/fsm_core_diagnostics.json");
const SPEC: fsm_fixture::Evidence = fsm_fixture::Evidence {
    text_hash: 0x51beeb9588fde158,
    reference_hash: 0x75a9db633300a720,
    reference_sha: "68ab23dbf8028937daf73590064b6f9096164b87b9779f8cd2a2cbe0a1760925",
    generator_hash: 0x32fe862729e8bff4,
    generator_sha: "7d4274421b9dcb8813c7c3bfb98663acdd59bc83c139ed0a92d965a7748c30df",
    diagnostics_hash: 0xcac805bf6ef1f087,
    records: 1506,
    scenarios: 64,
    fields: 14,
    probes: 7,
};
#[test]
fn evidence_integrity_and_corruptions() {
    fsm_fixture::validate(SPEC, TEXT, REFERENCE, GENERATOR, DIAGNOSTICS);
    fsm_fixture::corruptions(SPEC, TEXT, REFERENCE, GENERATOR, DIAGNOSTICS);
}
