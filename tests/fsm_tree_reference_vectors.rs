#[allow(dead_code)]
#[path = "support/fsm_fixture.rs"]
mod fsm_fixture;
const TEXT: &str = include_str!("vectors/fsm_tree/fsm_tree_vectors.tsv");
const REFERENCE: &str = include_str!("vectors/fsm_tree/fsm_tree_provenance.json");
const GENERATOR: &str = include_str!("vectors/fsm_tree/fsm_tree_generator_provenance.json");
const DIAGNOSTICS: &str = include_str!("vectors/fsm_tree/fsm_tree_diagnostics.json");
const SPEC: fsm_fixture::Evidence = fsm_fixture::Evidence {
    text_hash: 0x231202fa3256923f,
    reference_hash: 0x75a9db633300a720,
    reference_sha: "68ab23dbf8028937daf73590064b6f9096164b87b9779f8cd2a2cbe0a1760925",
    generator_hash: 0xc9e4514fae3dc07d,
    generator_sha: "bae7d36cc5557a3519801ba7cc9081c2557e78b761c3291a73ba183ac1abc9ff",
    diagnostics_hash: 0x3131b4d69aca4b2c,
    records: 2010,
    scenarios: 134,
    fields: 43,
    probes: 5,
};
#[test]
fn evidence_integrity_and_corruptions() {
    fsm_fixture::validate(SPEC, TEXT, REFERENCE, GENERATOR, DIAGNOSTICS);
    fsm_fixture::corruptions(SPEC, TEXT, REFERENCE, GENERATOR, DIAGNOSTICS);
}
