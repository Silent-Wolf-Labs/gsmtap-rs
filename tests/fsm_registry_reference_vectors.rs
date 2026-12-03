#[allow(dead_code)]
#[path = "support/fsm_fixture.rs"]
mod fsm_fixture;
const TEXT: &str = include_str!("vectors/fsm_registry/fsm_registry_vectors.tsv");
const REFERENCE: &str = include_str!("vectors/fsm_registry/fsm_registry_provenance.json");
const GENERATOR: &str = include_str!("vectors/fsm_registry/fsm_registry_generator_provenance.json");
const DIAGNOSTICS: &str = include_str!("vectors/fsm_registry/fsm_registry_diagnostics.json");
const SPEC: fsm_fixture::Evidence = fsm_fixture::Evidence {
    text_hash: 0xa23677c667bdef45,
    reference_hash: 0x75a9db633300a720,
    reference_sha: "68ab23dbf8028937daf73590064b6f9096164b87b9779f8cd2a2cbe0a1760925",
    generator_hash: 0x77e42317292755ed,
    generator_sha: "2ea4e855f23a6d496218b6f45719076eadedd3c10f84ee077818cda6971d6122",
    diagnostics_hash: 0x32a8f787015834bb,
    records: 1524,
    scenarios: 127,
    fields: 32,
    probes: 2,
};
#[test]
fn evidence_integrity_and_corruptions() {
    fsm_fixture::validate(SPEC, TEXT, REFERENCE, GENERATOR, DIAGNOSTICS);
    fsm_fixture::corruptions(SPEC, TEXT, REFERENCE, GENERATOR, DIAGNOSTICS);
}
