# libosmocore reference harnesses

Each directory here holds direct-call C harnesses for one libosmocore module.
A harness calls public libosmocore APIs and records return values, complete
buffer contents and callback traces. Those recordings, committed under
`tests/vectors/`, are the baseline for osmocore-rs:

1. **Recorded outputs are the baseline.** Records come from direct C
   calls only, never from Rust or from a reimplementation inside a harness. The
   records show what C did, bugs included; they are not corrected.
2. **Correct behavior is the goal.** The 3GPP specifications and libosmocore's
   documented API contracts are the requirements. Where C has a bug,
   osmocore-rs documents it and its tests expect the specified value instead.
3. **The C source was consulted** to understand those results and decide what
   carries over to Rust.
4. **osmocore-rs is idiomatic Rust** verified against the fixtures. No C code,
   comments or data tables were copied.

gsmtap-rs validates the fixtures' structure, provenance and integrity.
osmocore-rs compares its implementation against the same records in its own
compatibility tests.

## Modules

| Module | Harness | Fixtures | APIs recorded |
| --- | --- | --- | --- |
| GSMTAP | [`gsmtap/`](gsmtap/README.md) | `tests/vectors/*.json`, `tests/vectors/gsmtap_constants/` | `gsmtap_makemsg_ex`, `gsmtap_makemsg`, `gsmtap.h` constants |
| BCD | [`bcd/`](bcd/README.md) | `tests/vectors/bcd/` | BCD digit and string conversion |
| Hexparse | [`hexparse/`](hexparse/README.md) | `tests/vectors/hexparse/` | `osmo_hexparse` |
| Bit packing | [`bits/`](bits/README.md) | `tests/vectors/bits/` | Packed, unpacked and soft bit conversion |
| Base64 | [`base64/`](base64/README.md) | `tests/vectors/base64/` | Base64 encode and decode |
| PRBS | [`prbs/`](prbs/README.md) | `tests/vectors/prbs/` | `osmo_prbs_*` |
| GSM 05.02 | [`gsm0502/`](gsm0502/README.md) | `tests/vectors/gsm0502/` | `gsm0502_*`, `GSM_TDMA_FN_*`, `GSM_NBITS_*` |
| GSM 05.03 channel coding | [`gsm0503/`](gsm0503/README.md) | `tests/vectors/gsm0503/` | `gsm0503_xcch_*`, `gsm0503_tch_fr_*` (FR, EFR and FACCH/F) with `gsm0503_tch_burst_*`, `gsm0503_tch_hr_*` (HR and FACCH/H), `gsm0503_pdtch_encode` and `_decode` (CS-1 to CS-4), `gsm0503_tch_afs_*` (AMR and FACCH/F), `gsm0503_tch_ahs_*` (AMR and FACCH/H), the CSD `gsm0503_tch_fr144_*`, `_fr96_*`, `_fr48_*`, `_hr48_*`, `_fr24_*` and `_hr24_*` with `gsm0503_tch_f96_interleave` and `_deinterleave`, `gsm0503_detect_afs_dtx_frame2`, `gsm0503_detect_ahs_dtx_frame2`, `gsm0503_amr_dtx_frame_name`, `gsm0503_rach_ext_encode`, `gsm0503_rach_decode_ber`, `gsm0503_rach_ext_decode_ber`, `gsm0503_sch_*`, the 45 `gsm0503_*` convolutional codes, the `gsm0503_parity` CRC descriptors, `gsm610_bitorder`, `gsm660_bitorder`, `gsm620_unvoiced_bitorder`, `gsm620_voiced_bitorder` |
| Speech codecs | [`codec/`](codec/README.md) | `tests/vectors/codec/` | The FR, EFR and HR SID checks, classifiers, resets and preening, the silence and homing frames and `gsm610_rtp_bit_offsets`; FR error concealment: `osmo_ecu_init`, `osmo_ecu_frame_in`, `osmo_ecu_frame_out`, `osmo_ecu_is_dtx_pause`, `osmo_ecu_destroy`; the AMR helpers of `gsm690.c`: `osmo_amr_s_to_d`, `osmo_amr_d_to_s`, `osmo_amr_param_to_sbits`, `osmo_amr_sbits_to_param`, `osmo_amr_rtp_enc`, `osmo_amr_rtp_dec`, `osmo_amr_type_name`, `osmo_amr_is_speech`, the `gsm690_*_bitorder` tables, `gsm690_bitlength`, `osmo_amr_sbits_per_mode`, `osmo_amr_params_per_mode`, `osmo_amr_dhf_*` |
| gsm_utils | [`gsm_utils/`](gsm_utils/README.md) | `tests/vectors/gsm_utils/` | Bands, power, ARFCNs, `gsm_time`, RFN, TLLI, classmark and RACH helpers; `gsm_7bit_*`, `gsm_septet_*`, `gsm_get_octet_len` |
| IP addresses as text | [`sockaddr_str/`](sockaddr_str/README.md) | `tests/vectors/sockaddr_str/` | `osmo_sockaddr_str_*`, `osmo_ip_str_type` |
| String ringbuffers | [`strrb/`](strrb/README.md) | `tests/vectors/strrb/` | `osmo_strrb_*` |
| Use counts | [`use_count/`](use_count/README.md) | `tests/vectors/use_count/` | `osmo_use_count_*` |
| A5 ciphers | [`a5/`](a5/README.md) | `tests/vectors/a5/` | `osmo_a5` for A5/0 to A5/4, `osmo_a5_fn_count` |
| KASUMI | [`kasumi/`](kasumi/README.md) | `tests/vectors/kasumi/` | `_kasumi`, `_kasumi_key_expand`, `_kasumi_kgcore`, `_a5_3`, `_a5_4` |
| GEA ciphers | [`gea/`](gea/README.md) | `tests/vectors/gea/` | `gprs_cipher_run` for GEA3 and GEA4, `gprs_cipher_gen_input_*`, `gprs_cipher_key_length`, `gprs_cipher_supported`, `gprs_cipher_names` |
| COMP128 and XOR-2G | [`comp128/`](comp128/README.md) | `tests/vectors/comp128/` | `comp128`, `comp128v2`, `comp128v3`, `osmo_auth_gen_vec2` for COMP128 and XOR-2G |
| Authentication | [`auth/`](auth/README.md) | `tests/vectors/auth/` | `osmo_auth_*` for Milenage and XOR-3G, `osmo_c4`, the Milenage functions |
| TUAK | [`tuak/`](tuak/README.md) | `tests/vectors/tuak/` | `tuak_f1`, `tuak_f1star`, `tuak_f2345`, `tuak_f5star`, `tuak_opc_gen`, `osmo_auth_gen_vec2` and `osmo_auth_gen_vec_auts2` for TUAK |
| osmo-auc-gen | [`osmo-auc-gen/`](osmo-auc-gen/README.md) | `tests/vectors/osmo-auc-gen/` | The `osmo-auc-gen` utility's exit status, stdout and stderr |
| Key derivation | [`kdf/`](kdf/README.md) | `tests/vectors/kdf/` | `osmo_kdf_kc128`, `osmo_kdf_kasme`, `osmo_kdf_enb`, `osmo_kdf_nh`, `osmo_kdf_nas` |
| 3GPP TS 23.003 identities | [`gsm23003/`](gsm23003/README.md) | `tests/vectors/gsm23003/` | `osmo_*_str_valid`, `osmo_mnc_from_str`, `osmo_mcc_from_str`, the `osmo_*_name` and `osmo_*_cmp` functions, `osmo_gen_*_domain`, `osmo_parse_*_domain` |
| 3GPP TS 23.236 NRIs | [`gsm23236/`](gsm23236/README.md) | `tests/vectors/gsm23236/` | `osmo_nri_v_*`, `osmo_tmsi_nri_v_*`, `osmo_nri_range_*`, `osmo_nri_ranges_add`, `osmo_nri_ranges_del`, `osmo_nri_ranges_vty_*`, `osmo_nri_ranges_to_str_*` |
| 3GPP TS 24.008 identity encodings | [`gsm48/`](gsm48/README.md) | `tests/vectors/gsm48/` | `osmo_plmn_to_bcd`, `osmo_plmn_from_bcd`, `gsm48_*_lai*`, `osmo_routing_area_id_*`, `gsm48_*_ra*`, `osmo_rai_name*`, `osmo_mobile_identity_*`, `gsm48_generate_mid*`, `gsm48_mi_to_string`, `osmo_mi_name*`, `gsm48_mi_type_name` |
| 3GPP TS 24.008 BCD numbers | [`gsm48_ie/`](gsm48_ie/README.md) | `tests/vectors/gsm48_ie/` | `gsm48_encode_bcd_number`, `gsm48_decode_bcd_number2`, `gsm48_decode_bcd_number` |
| BSSMAP protocol | [`gsm0808/`](gsm0808/README.md) | `tests/vectors/gsm0808/` | `gsm0808_att_tlvdef`, `gsm0808_*_name`, `gsm0808_enc_cause`, `gsm0808_get_cause`, `gsm0808_diagnostics_*_location_str`, `osmo_enc_gcr`, `osmo_dec_gcr`, `osmo_gcr_eq` |
| BSSMAP cell identifiers | [`gsm0808/`](gsm0808/README.md) | `tests/vectors/gsm0808/` | `gsm0808_enc_cell_id*`, `gsm0808_dec_cell_id*`, `gsm0808_decode_cell_id_u`, `gsm0808_msgb_put_cell_id_u`, `gsm0808_cell_id_*`, `gsm0808_cell_ids_match` |
| BSSMAP channel elements | [`gsm0808/`](gsm0808/README.md) | `tests/vectors/gsm0808/` | `gsm0808_*_speech_codec*`, `gsm0808_*_channel_type*`, `gsm0808_*_aoip_trasp_addr`, `gsm0808_*_encrypt_info`, `gsm0808_*_kc128`, `gsm0808_*_lcls`, `gsm0808_dec_osmux_cid`, `gsm0808_dec_call_id`, `gsm0808_amr_*`, `gsm0808_sc_cfg_from_gsm48_mr_cfg`, `gsm48_mr_cfg_from_gsm0808_sc_cfg`, `osmo_lcls_dump*`, `osmo_gcr_dump*` |
| BSSMAP connection messages | [`gsm0808/`](gsm0808/README.md) | `tests/vectors/gsm0808/` | `gsm0808_create_layer3_2`, `gsm0808_create_reset`, `gsm0808_create_reset_ack`, `gsm0808_create_clear_rqst`, `gsm0808_create_clear_command`, `gsm0808_create_clear_command2`, `gsm0808_create_clear_complete`, `gsm0808_create_cipher`, `gsm0808_create_cipher2`, `gsm0808_create_cipher_complete`, `gsm0808_create_cipher_reject`, `gsm0808_create_cipher_reject_ext`, `gsm0808_create_classmark_request`, `gsm0808_create_classmark_update`, `gsm0808_create_sapi_reject_cause`, `gsm0808_create_lcls_conn_ctrl`, `gsm0808_create_lcls_conn_ctrl_ack`, `gsm0808_create_lcls_notification`, `gsm0808_create_ass`, `gsm0808_create_ass2`, `gsm0808_create_ass_compl`, `gsm0808_create_ass_compl2`, `gsm0808_create_assignment_completed`, `gsm0808_create_ass_fail`, `gsm0808_create_assignment_failure`, `gsm0808_create_paging2`, `gsm0808_create_common_id`, `gsm0808_create_dtap`, `gsm0808_create_paging`, `gsm0808_prepend_dtap_header` |
| BSSMAP handover messages | [`gsm0808/`](gsm0808/README.md) | `tests/vectors/gsm0808/` | `gsm0808_create_handover_required`, `gsm0808_create_handover_required_reject`, `gsm0808_create_handover_request`, `gsm0808_create_handover_request_ack`, `gsm0808_create_handover_request_ack2`, `gsm0808_create_handover_command`, `gsm0808_create_handover_detect`, `gsm0808_create_handover_succeeded`, `gsm0808_create_handover_complete`, `gsm0808_create_handover_failure`, `gsm0808_create_handover_performed` |
| BSSMAP group calls | [`gsm0808/`](gsm0808/README.md) | `tests/vectors/gsm0808/` | `gsm0808_enc_group_callref`, `gsm0808_dec_group_callref`, `gsm0808_enc_priority`, `gsm0808_dec_priority`, `gsm0808_enc_vgcs_feature_flags`, `gsm0808_dec_vgcs_feature_flags`, `gsm0808_enc_data_identity`, `gsm0808_dec_data_identity`, `gsm0808_enc_msisdn`, `gsm0808_dec_msisdn`, `gsm0808_enc_talker_identity`, `gsm0808_dec_talker_identity`, `gsm0808_enc_assign_req`, `gsm0808_dec_assign_req`, `gsm0808_create_vgcs_vbs_setup`, `gsm0808_create_vgcs_vbs_setup_ack`, `gsm0808_create_vgcs_vbs_setup_refuse`, `gsm0808_create_vgcs_vbs_assign_req`, `gsm0808_create_vgcs_vbs_assign_res`, `gsm0808_create_vgcs_vbs_assign_fail`, `gsm0808_create_uplink_request`, `gsm0808_create_uplink_request_ack`, `gsm0808_create_uplink_request_cnf`, `gsm0808_create_uplink_app_data`, `gsm0808_create_uplink_release_ind`, `gsm0808_create_uplink_reject_cmd`, `gsm0808_create_uplink_release_cmd`, `gsm0808_create_uplink_seized_cmd`, `gsm0808_create_vgcs_additional_info`, `gsm0808_create_vgcs_vbs_area_cell_info`, `gsm0808_create_vgcs_vbs_assign_stat`, `gsm0808_create_vgcs_sms`, `gsm0808_create_notification_data` |
| BSSMAP location services | [`gsm0808/`](gsm0808/README.md) | `tests/vectors/gsm0808/` | `gsm0808_create_perform_location_request`, `gsm0808_create_perform_location_response`, `gsm0808_create_perform_location_abort`, `osmo_bssmap_le_ie_enc_location_type`, `osmo_bssmap_le_ie_dec_location_type`, `osmo_lcs_cause_enc`, `osmo_lcs_cause_dec`, `osmo_gad_enc`, `osmo_gad_dec`, `osmo_gad_raw_read`, `osmo_gad_raw_write`, `osmo_gad_to_str_buf`, `osmo_gad_type_name`, `osmo_gad_enc_lat`, `osmo_gad_dec_lat`, `osmo_gad_enc_lon`, `osmo_gad_dec_lon`, `osmo_gad_enc_unc`, `osmo_gad_dec_unc` |
| BSSLAP | [`bsslap/`](bsslap/README.md) | `tests/vectors/bsslap/` | `osmo_bsslap_enc`, `osmo_bsslap_dec`, `osmo_bsslap_msgt_names` |
| BSSMAP-LE | [`bssmap_le/`](bssmap_le/README.md) | `tests/vectors/bssmap_le/` | `osmo_bssap_le_enc`, `osmo_bssap_le_dec`, `osmo_bssmap_le_msgt`, `osmo_bssmap_le_msgt_names`, `osmo_bssap_le_pdu_to_str_buf`, `osmo_bssap_le_pdu_to_str_c` |
| TLV | [`tlv/`](tlv/README.md) | `tests/vectors/tlv/` | `tlv_*`, `osmo_tlvp_*`, `osmo_shift_*`, `osmo_tlv_prot_*`, `msgb_*` TLV helpers |
| Bit vectors | [`bitvec/`](bitvec/README.md) | `tests/vectors/bitvec/` | `bitvec_*` |
| Message buffers | [`msgb/`](msgb/README.md) | `tests/vectors/msgb/` | `msgb_*` |
| Primitives | [`prim/`](prim/README.md) | `tests/vectors/prim/` | `osmo_prim_*` |
| CRC | [`crc/`](crc/README.md) | `tests/vectors/crc/` | CRC-16/CCITT and generic CRC 8/16/32/64 |
| Convolutional codes | [`conv/`](conv/README.md) | `tests/vectors/conv/` | `osmo_conv_*` |
| Time and timers | [`time/`](time/README.md) | `tests/vectors/time/` | Clock, timeval/timespec and `osmo_timer_*` |
| TDef | [`tdef/`](tdef/README.md) | `tests/vectors/tdef/` | `osmo_tdef_*` |
| time_cc | [`time_cc/`](time_cc/README.md) | `tests/vectors/time_cc/` | `osmo_time_cc_*` |
| Rate counters | [`rate_ctr/`](rate_ctr/README.md) | `tests/vectors/rate_ctr/`, `tests/vectors/rate_ctr_group/` | Counters, groups and interval rollups |
| FSM | [`fsm/`](fsm/README.md) | `tests/vectors/fsm_*/` | `osmo_fsm_*` |
| Networking | [`network/`](network/README.md) | `tests/vectors/net/` | `osmo_sock_init2`, `osmo_sock_set_dscp` |

## The C checkout

Every runner builds against the libosmocore checkout at
`../libosmocore-rs/libosmocore`, relative to this repository. The checkout is
intentionally untracked and has no `.git`. Runners fail if it is missing or a
pinned file differs; they never fall back to another checkout or a system
installation. Do not modify it.

Never take a revision from a parent repository. The checkout was exported with
`git archive` from upstream revision `d2886bf3e648284ec798947b87f70022cf64d643`
(master on 2026-12-02), with `.tarball-version` written so the build doesn't
take its version from a parent repository. Where a module names that revision,
its pinned files were compared byte-for-byte with that revision. Elsewhere the
revision is recorded as `unknown`.

For other tools that need an installed library, source
`scripts/libosmocore-env.sh` in Bash. It selects this checkout's `_install/`
directory and rejects `LIBOSMOCORE_ROOT` values that point elsewhere.

## Two kinds of runner

**Library runners** (gsmtap, bcd, hexparse, bits, base64, prbs, use_count, strrb, sockaddr_str, gsm0502, gsm_utils, a5, comp128, auth, kasumi, gea, tuak, kdf, osmo-auc-gen, gsm23003, gsm23236, gsm48, gsm48_ie, gsm0808, bsslap, bssmap_le, gsm0503, codec, tlv,
bitvec, msgb, prim, crc, network) run `make` in the checkout's `src/core` and link
the harness against that library with an rpath; gsm0502, gsm_utils, a5, comp128, auth, gea, kdf, gsm23236, gsm48, gsm48_ie, gsm0808, bsslap, bssmap_le and tlv also build and link
`src/gsm`, kasumi, tuak and gsm23003 build `src/isdn` and `src/gsm` and link `src/gsm`'s internal
`libgsmint.a` archive, osmo-auc-gen builds `src/isdn` and `src/gsm` and compiles the checkout's
`utils/osmo-auc-gen.c` against them, gsm0503 also builds `src/codec`, `src/gsm` and `src/coding`, and codec builds and links `src/codec`. All except
gsmtap first check SHA-256 hashes of the C sources and headers they exercise. The
bits, base64, prbs, use_count, strrb, sockaddr_str, gsm0502, gsm_utils, a5, comp128, auth, kasumi, gea, tuak, kdf, osmo-auc-gen, gsm23003, gsm23236, gsm48, gsm48_ie, gsm0808, bsslap, bssmap_le, gsm0503, codec, tlv, bitvec, msgb, prim, crc and network runners
also replace `LD_LIBRARY_PATH` and clear
`LD_PRELOAD` at run time. Their fixtures are JSON, NDJSON or TSV.

**Exact-source runners** (conv, time, tdef, time_cc, rate_ctr, fsm) never
rebuild the checkout. They compile the exact participating sources into
temporary executables. Each family has two manifests, which are also copied
next to its fixtures:

- `<family>_provenance.json` pins every participating source and header and
  the platform headers, and for most families the compiler too. The runner
  checks every transitive include against it.
- `<family>_generator_provenance.json` pins the harness, the runner and the
  digest of the source manifest.

Fixture metadata records both manifest digests, and the readers pin them. The
fixtures are NDJSON or TSV with a leading metadata record. These runners share
a set of modes:

| Mode | Output |
| --- | --- |
| `all` (default) | Golden observations on stdout. |
| `--verify` | Checks the manifests and exits without writing observations. |
| `--audit` | Reruns the golden domain under ASan and UBSan, then requires the expected diagnostics from the excluded unsafe cases. LSan is disabled under ptrace. |
| `--diagnostics` | Isolated unsafe probes as JSON. These are never golden results. |

Unsafe C calls, such as undefined shifts, null pointers and out-of-bounds
access, are never golden cases. Where a module needs evidence about them, it
records separate diagnostics. Rust safety behavior for those calls is tested in
osmocore-rs.

## Regenerating and checking

Fixtures of 5 MB or more are stored as `*.gz`, compressed with `gzip -9n` by the
generator. Fingerprints and hashes apply to the decompressed text. To review a
changed fixture as text, run `git config diff.gz.textconv "gzip -dc"` once per clone.

From this repository root:

```bash
./scripts/generate-reference-vectors.sh
git status tests/vectors
./scripts/compare-shared-fixtures.sh
```

The generator runs every runner except network, publishes each family only
after all of its outputs succeed and copies the exact-source manifests next to
their fixtures. A clean `git status` means the C output still matches the
committed fixtures. `compare-shared-fixtures.sh` checks that every fixture,
reader and manifest matches its osmocore-rs copy, and that the manifests next
to the fixtures match the ones here. Each module's README gives the commands
for checking only that module.

Ordinary `cargo test` reads the committed fixtures and needs no C build.

## Changing fixtures or runners

Review every regeneration diff, including unrelated existing fixtures, and
explain any changed byte before accepting it. Case names, inputs, order and
counts are frozen in the readers; changing them is a fixture-contract change.

For an exact-source family, editing the harness or runner changes its hash. To
carry that through:

1. Update the hash in `<family>_generator_provenance.json`. A source or build
   input change goes into `<family>_provenance.json` first, and then its new
   digest into the generator manifest.
2. Regenerate with the generator.
3. Update the manifest digests and FNV-1a fingerprints that the readers pin, in
   `tests/support/` and in the FSM tests, then run `cargo test`.
4. Copy the changed fixtures and readers to osmocore-rs, update the
   osmocore-rs-only tests that pin the same values, then run
   `./scripts/compare-shared-fixtures.sh` and the osmocore-rs test suite.

The FNV-1a fingerprints check fixture integrity. They are not a cryptographic
authenticity claim.
