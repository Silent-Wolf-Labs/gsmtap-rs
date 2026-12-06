#[path = "support/gsm0503_fixture.rs"]
mod fixture;

const FIXTURE: &str = include_str!("vectors/gsm0503/xcch_vectors.ndjson");

#[test]
fn gsm0503_fixture_has_the_recorded_c_observations() {
    let total: usize = fixture::SECTIONS.iter().map(|(_, count)| count).sum();
    assert_eq!(fixture::validate(FIXTURE).len(), total);
}

#[test]
fn gsm0503_fixture_rejects_corruption() {
    fixture::check_corruptions(FIXTURE);
}

#[path = "support/gsm0503_codes_fixture.rs"]
mod codes_fixture;

const CODES_FIXTURE: &str = include_str!("vectors/gsm0503/codes_vectors.ndjson");

#[test]
fn gsm0503_codes_fixture_has_the_recorded_c_observations() {
    let per_code = 1 + codes_fixture::CODE_CASES.len();
    let per_crc = 1 + codes_fixture::CRC_CASES.len();
    let total =
        codes_fixture::UPSTREAM_LENGTHS.len() * per_code + codes_fixture::CRCS.len() * per_crc;
    assert_eq!(codes_fixture::validate(CODES_FIXTURE).len(), total);
}

#[test]
fn gsm0503_codes_fixture_rejects_corruption() {
    codes_fixture::check_corruptions(CODES_FIXTURE);
}

#[path = "support/gsm0503_tch_fr_fixture.rs"]
mod tch_fr_fixture;

const TCH_FR_FIXTURE: &str = include_str!("vectors/gsm0503/tch_fr_vectors.ndjson");

#[test]
fn gsm0503_tch_fr_fixture_has_the_recorded_c_observations() {
    let total: usize = tch_fr_fixture::SECTIONS
        .iter()
        .map(|(_, count)| count)
        .sum();
    assert_eq!(tch_fr_fixture::validate(TCH_FR_FIXTURE).len(), total);
}

#[test]
fn gsm0503_tch_fr_fixture_rejects_corruption() {
    tch_fr_fixture::check_corruptions(TCH_FR_FIXTURE);
}

#[path = "support/gsm0503_tch_hr_fixture.rs"]
mod tch_hr_fixture;

const TCH_HR_FIXTURE: &str = include_str!("vectors/gsm0503/tch_hr_vectors.ndjson");

#[test]
fn gsm0503_tch_hr_fixture_has_the_recorded_c_observations() {
    let total: usize = tch_hr_fixture::SECTIONS
        .iter()
        .map(|(_, count)| count)
        .sum();
    assert_eq!(tch_hr_fixture::validate(TCH_HR_FIXTURE).len(), total);
}

#[test]
fn gsm0503_tch_hr_fixture_rejects_corruption() {
    tch_hr_fixture::check_corruptions(TCH_HR_FIXTURE);
}

#[path = "support/gsm0503_pdtch_fixture.rs"]
mod pdtch_fixture;

const PDTCH_FIXTURE: &str = include_str!("vectors/gsm0503/pdtch_vectors.ndjson");

#[test]
fn gsm0503_pdtch_fixture_has_the_recorded_c_observations() {
    let total: usize = pdtch_fixture::SECTIONS.iter().map(|(_, count)| count).sum();
    assert_eq!(pdtch_fixture::validate(PDTCH_FIXTURE).len(), total);
}

#[test]
fn gsm0503_pdtch_fixture_rejects_corruption() {
    pdtch_fixture::check_corruptions(PDTCH_FIXTURE);
}

#[path = "support/gsm0503_tch_afs_fixture.rs"]
mod tch_afs_fixture;

const TCH_AFS_FIXTURE: &str = include_str!("vectors/gsm0503/tch_afs_vectors.ndjson");

#[test]
fn gsm0503_tch_afs_fixture_has_the_recorded_c_observations() {
    let total: usize = tch_afs_fixture::SECTIONS
        .iter()
        .map(|(_, count)| count)
        .sum();
    assert_eq!(tch_afs_fixture::validate(TCH_AFS_FIXTURE).len(), total);
}

#[test]
fn gsm0503_tch_afs_fixture_rejects_corruption() {
    tch_afs_fixture::check_corruptions(TCH_AFS_FIXTURE);
}

#[path = "support/gsm0503_tch_ahs_fixture.rs"]
mod tch_ahs_fixture;

const TCH_AHS_FIXTURE: &str = include_str!("vectors/gsm0503/tch_ahs_vectors.ndjson");

#[test]
fn gsm0503_tch_ahs_fixture_has_the_recorded_c_observations() {
    let total: usize = tch_ahs_fixture::SECTIONS
        .iter()
        .map(|(_, count)| count)
        .sum();
    assert_eq!(tch_ahs_fixture::validate(TCH_AHS_FIXTURE).len(), total);
}

#[test]
fn gsm0503_tch_ahs_fixture_rejects_corruption() {
    tch_ahs_fixture::check_corruptions(TCH_AHS_FIXTURE);
}

#[path = "support/gsm0503_csd_fixture.rs"]
mod csd_fixture;

const CSD_FIXTURE: &str = include_str!("vectors/gsm0503/csd_vectors.ndjson");

#[test]
fn gsm0503_csd_fixture_has_the_recorded_c_observations() {
    let total: usize = csd_fixture::SECTIONS.iter().map(|(_, count)| count).sum();
    assert_eq!(csd_fixture::validate(CSD_FIXTURE).len(), total);
}

#[test]
fn gsm0503_csd_fixture_rejects_corruption() {
    csd_fixture::check_corruptions(CSD_FIXTURE);
}

#[path = "support/gsm0503_egprs_fixture.rs"]
mod egprs_fixture;

const EGPRS_FIXTURE: &str = include_str!("vectors/gsm0503/egprs_vectors.ndjson");

#[test]
fn gsm0503_egprs_fixture_has_the_recorded_c_observations() {
    let total: usize = egprs_fixture::SECTIONS.iter().map(|(_, count)| count).sum();
    assert_eq!(egprs_fixture::validate(EGPRS_FIXTURE).len(), total);
}

#[test]
fn gsm0503_egprs_fixture_rejects_corruption() {
    egprs_fixture::check_corruptions(EGPRS_FIXTURE);
}

#[path = "support/gsm0503_rach_sch_fixture.rs"]
mod rach_sch_fixture;

const RACH_SCH_FIXTURE: &str = include_str!("vectors/gsm0503/rach_sch_vectors.ndjson");

#[test]
fn gsm0503_rach_sch_fixture_has_the_recorded_c_observations() {
    let total: usize = rach_sch_fixture::SECTIONS
        .iter()
        .map(|(_, count)| count)
        .sum();
    assert_eq!(rach_sch_fixture::validate(RACH_SCH_FIXTURE).len(), total);
}

#[test]
fn gsm0503_rach_sch_fixture_rejects_corruption() {
    rach_sch_fixture::check_corruptions(RACH_SCH_FIXTURE);
}
