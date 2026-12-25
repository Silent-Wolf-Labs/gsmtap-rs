#!/usr/bin/env sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repository_root=$(CDPATH= cd -- "$script_dir/.." && pwd)
output_dir="$repository_root/tests/vectors"

# Each direct-call runner resolves and builds the canonical local C checkout.

mkdir -p "$output_dir"
case_names=$("$repository_root/reference/gsmtap/run_gsmtap_makemsg_ex_vector.sh" --list)
for case_name in $case_names; do
	"$repository_root/reference/gsmtap/run_gsmtap_makemsg_ex_vector.sh" --case "$case_name" \
		> "$output_dir/$case_name.json"
done

gsmtap_constants_output_dir="$output_dir/gsmtap_constants"
mkdir -p "$gsmtap_constants_output_dir"
"$repository_root/reference/gsmtap/run_gsmtap_constants_vector.sh" \
	> "$gsmtap_constants_output_dir/gsmtap_constants.ndjson"

bcd_output_dir="$output_dir/bcd"
mkdir -p "$bcd_output_dir"
"$repository_root/reference/bcd/run_bcd_conversion_vector.sh" \
	> "$bcd_output_dir/bcd_conversion_vectors.json"

hexparse_output_dir="$output_dir/hexparse"
mkdir -p "$hexparse_output_dir"
"$repository_root/reference/hexparse/run_hexparse_vector.sh" \
	> "$hexparse_output_dir/hexparse_buffer_vectors.json"

bits_output_dir="$output_dir/bits"
mkdir -p "$bits_output_dir"
"$repository_root/reference/bits/run_bit_packing_vector.sh" \
	> "$bits_output_dir/bit_packing_vectors.json"

"$repository_root/reference/bits/run_bit_packing_ext_vector.sh" \
	> "$bits_output_dir/bit_packing_ext_vectors.json"

"$repository_root/reference/bits/run_soft_bits_vector.sh" > "$bits_output_dir/soft_bits.ndjson"

base64_output_dir="$output_dir/base64"
mkdir -p "$base64_output_dir"
"$repository_root/reference/base64/run_base64_buffer_vector.sh" > "$base64_output_dir/base64_buffer_vectors.json"

prbs_output_dir="$output_dir/prbs"
mkdir -p "$prbs_output_dir"
"$repository_root/reference/prbs/run_prbs_vector.sh" > "$prbs_output_dir/prbs_vectors.ndjson"

gsm0502_output_dir="$output_dir/gsm0502"
mkdir -p "$gsm0502_output_dir"
"$repository_root/reference/gsm0502/run_gsm0502_vector.sh" > "$gsm0502_output_dir/gsm0502_vectors.ndjson"

gsm_utils_output_dir="$output_dir/gsm_utils"
mkdir -p "$gsm_utils_output_dir"
"$repository_root/reference/gsm_utils/run_gsm_utils_numeric_vector.sh" > "$gsm_utils_output_dir/gsm_utils_numeric_vectors.ndjson"
"$repository_root/reference/gsm_utils/run_gsm_utils_7bit_vector.sh" > "$gsm_utils_output_dir/gsm_utils_7bit_vectors.ndjson"

strrb_output_dir="$output_dir/strrb"
mkdir -p "$strrb_output_dir"
"$repository_root/reference/strrb/run_strrb_vector.sh" > "$strrb_output_dir/strrb_vectors.ndjson"

sockaddr_str_output_dir="$output_dir/sockaddr_str"
mkdir -p "$sockaddr_str_output_dir"
"$repository_root/reference/sockaddr_str/run_sockaddr_str_vector.sh" > "$sockaddr_str_output_dir/sockaddr_str_vectors.ndjson"

use_count_output_dir="$output_dir/use_count"
mkdir -p "$use_count_output_dir"
"$repository_root/reference/use_count/run_use_count_vector.sh" > "$use_count_output_dir/use_count_vectors.ndjson"

a5_output_dir="$output_dir/a5"
mkdir -p "$a5_output_dir"
"$repository_root/reference/a5/run_a5_vector.sh" > "$a5_output_dir/a5_vectors.ndjson"

comp128_output_dir="$output_dir/comp128"
mkdir -p "$comp128_output_dir"
"$repository_root/reference/comp128/run_comp128_vector.sh" > "$comp128_output_dir/comp128_vectors.ndjson"

auth_output_dir="$output_dir/auth"
mkdir -p "$auth_output_dir"
"$repository_root/reference/auth/run_auth_vector.sh" > "$auth_output_dir/auth_vectors.ndjson"

kasumi_output_dir="$output_dir/kasumi"
mkdir -p "$kasumi_output_dir"
"$repository_root/reference/kasumi/run_kasumi_vector.sh" > "$kasumi_output_dir/kasumi_vectors.ndjson"

gea_output_dir="$output_dir/gea"
mkdir -p "$gea_output_dir"
"$repository_root/reference/gea/run_gea_vector.sh" > "$gea_output_dir/gea_vectors.ndjson"

tuak_output_dir="$output_dir/tuak"
mkdir -p "$tuak_output_dir"
"$repository_root/reference/tuak/run_tuak_vector.sh" > "$tuak_output_dir/tuak_vectors.ndjson"

kdf_output_dir="$output_dir/kdf"
mkdir -p "$kdf_output_dir"
"$repository_root/reference/kdf/run_kdf_vector.sh" > "$kdf_output_dir/kdf_vectors.ndjson"

osmo_auc_gen_output_dir="$output_dir/osmo-auc-gen"
mkdir -p "$osmo_auc_gen_output_dir"
"$repository_root/reference/osmo-auc-gen/run_osmo_auc_gen_vector.sh" > "$osmo_auc_gen_output_dir/osmo_auc_gen_vectors.ndjson"

gsm23003_output_dir="$output_dir/gsm23003"
mkdir -p "$gsm23003_output_dir"
"$repository_root/reference/gsm23003/run_gsm23003_vector.sh" > "$gsm23003_output_dir/gsm23003_vectors.ndjson"

gsm23236_output_dir="$output_dir/gsm23236"
mkdir -p "$gsm23236_output_dir"
"$repository_root/reference/gsm23236/run_gsm23236_vector.sh" > "$gsm23236_output_dir/gsm23236_vectors.ndjson"

gsm48_output_dir="$output_dir/gsm48"
mkdir -p "$gsm48_output_dir"
"$repository_root/reference/gsm48/run_gsm48_vector.sh" > "$gsm48_output_dir/gsm48_vectors.ndjson"

gsm48_ie_output_dir="$output_dir/gsm48_ie"
mkdir -p "$gsm48_ie_output_dir"
"$repository_root/reference/gsm48_ie/run_gsm48_ie_vector.sh" > "$gsm48_ie_output_dir/gsm48_ie_vectors.ndjson"

gsm0808_output_dir="$output_dir/gsm0808"
mkdir -p "$gsm0808_output_dir"
"$repository_root/reference/gsm0808/run_protocol_vector.sh" > "$gsm0808_output_dir/protocol_vectors.ndjson"
"$repository_root/reference/gsm0808/run_cell_id_vector.sh" > "$gsm0808_output_dir/cell_id_vectors.ndjson"
"$repository_root/reference/gsm0808/run_channel_vector.sh" > "$gsm0808_output_dir/channel_vectors.ndjson"
"$repository_root/reference/gsm0808/run_message_vector.sh" > "$gsm0808_output_dir/message_vectors.ndjson"
"$repository_root/reference/gsm0808/run_handover_vector.sh" > "$gsm0808_output_dir/handover_vectors.ndjson"
"$repository_root/reference/gsm0808/run_group_call_vector.sh" > "$gsm0808_output_dir/group_call_vectors.ndjson"
"$repository_root/reference/gsm0808/run_location_vector.sh" > "$gsm0808_output_dir/location_vectors.ndjson"

bsslap_output_dir="$output_dir/bsslap"
mkdir -p "$bsslap_output_dir"
"$repository_root/reference/bsslap/run_bsslap_vector.sh" > "$bsslap_output_dir/bsslap_vectors.ndjson"

bssmap_le_output_dir="$output_dir/bssmap_le"
mkdir -p "$bssmap_le_output_dir"
"$repository_root/reference/bssmap_le/run_bssmap_le_vector.sh" > "$bssmap_le_output_dir/bssmap_le_vectors.ndjson"

tlv_output_dir="$output_dir/tlv"
mkdir -p "$tlv_output_dir"
"$repository_root/reference/tlv/run_tlv_vector.sh" > "$tlv_output_dir/tlv_vectors.ndjson"

gsm0503_output_dir="$output_dir/gsm0503"
mkdir -p "$gsm0503_output_dir"
"$repository_root/reference/gsm0503/run_xcch_vector.sh" > "$gsm0503_output_dir/xcch_vectors.ndjson"
"$repository_root/reference/gsm0503/run_codes_vector.sh" > "$gsm0503_output_dir/codes_vectors.ndjson"
"$repository_root/reference/gsm0503/run_tch_fr_vector.sh" > "$gsm0503_output_dir/tch_fr_vectors.ndjson"
"$repository_root/reference/gsm0503/run_tch_hr_vector.sh" > "$gsm0503_output_dir/tch_hr_vectors.ndjson"
"$repository_root/reference/gsm0503/run_pdtch_vector.sh" > "$gsm0503_output_dir/pdtch_vectors.ndjson"
"$repository_root/reference/gsm0503/run_tch_afs_vector.sh" > "$gsm0503_output_dir/tch_afs_vectors.ndjson"
"$repository_root/reference/gsm0503/run_tch_ahs_vector.sh" > "$gsm0503_output_dir/tch_ahs_vectors.ndjson"
"$repository_root/reference/gsm0503/run_csd_vector.sh" > "$gsm0503_output_dir/csd_vectors.ndjson"
"$repository_root/reference/gsm0503/run_egprs_vector.sh" > "$gsm0503_output_dir/egprs_vectors.ndjson"
"$repository_root/reference/gsm0503/run_rach_sch_vector.sh" > "$gsm0503_output_dir/rach_sch_vectors.ndjson"

codec_output_dir="$output_dir/codec"
mkdir -p "$codec_output_dir"
"$repository_root/reference/codec/run_amr_vector.sh" > "$codec_output_dir/amr_vectors.ndjson"
"$repository_root/reference/codec/run_sid_vector.sh" > "$codec_output_dir/sid_vectors.ndjson"
"$repository_root/reference/codec/run_ecu_vector.sh" > "$codec_output_dir/ecu_vectors.ndjson"

bitvec_output_dir="$output_dir/bitvec"
mkdir -p "$bitvec_output_dir"
"$repository_root/reference/bitvec/run_bitvec_vector.sh" > "$bitvec_output_dir/bitvec_vectors.json"
"$repository_root/reference/bitvec/run_bitvec_vector.sh" --buffers > "$bitvec_output_dir/bitvec_buffers_vectors.json"
"$repository_root/reference/bitvec/run_bitvec_vector.sh" --operations > "$bitvec_output_dir/bitvec_operations_vectors.json"
"$repository_root/reference/bitvec/run_bitvec_vector.sh" --adapters > "$bitvec_output_dir/bitvec_adapters_vectors.json"

msgb_output_dir="$output_dir/msgb"
mkdir -p "$msgb_output_dir"
"$repository_root/reference/msgb/run_msgb_vector.sh" > "$msgb_output_dir/msgb_vectors.json"
"$repository_root/reference/msgb/run_msgb_vector.sh" --layers > "$msgb_output_dir/msgb_layers_vectors.json"
"$repository_root/reference/msgb/run_msgb_vector.sh" --resize > "$msgb_output_dir/msgb_resize_vectors.json"
"$repository_root/reference/msgb/run_msgb_vector.sh" --adapters > "$msgb_output_dir/msgb_adapters_vectors.json"

prim_output_dir="$output_dir/prim"
mkdir -p "$prim_output_dir"
"$repository_root/reference/prim/run_prim_vector.sh" > "$prim_output_dir/prim_vectors.json"

crc_output_dir="$output_dir/crc"
mkdir -p "$crc_output_dir"
"$repository_root/reference/crc/run_crc_vector.sh" byte > "$crc_output_dir/crc_byte_vectors.json"
"$repository_root/reference/crc/run_crc_vector.sh" generic > "$crc_output_dir/crc_generic_vectors.json"

conv_output_dir="$output_dir/conv"
mkdir -p "$conv_output_dir"
conv_fresh=$(mktemp "$conv_output_dir/.conv_vectors.XXXXXX")
trap 'rm -f "$conv_fresh"' EXIT
trap 'exit 1' HUP INT TERM
"$repository_root/reference/conv/run_conv_vector.sh" all > "$conv_fresh"
cp "$repository_root/reference/conv/conv_provenance.json" "$conv_output_dir/"
cp "$repository_root/reference/conv/conv_generator_provenance.json" "$conv_output_dir/"
mv "$conv_fresh" "$conv_output_dir/conv_vectors.ndjson"

# Time evidence builds exact sources only in temporary storage. Publish atomically.
time_output_dir="$output_dir/time"
mkdir -p "$time_output_dir"
time_fresh=$(mktemp "$time_output_dir/.time_vectors.XXXXXX")
trap 'rm -f "$time_fresh"' EXIT
"$repository_root/reference/time/run_time_vector.sh" all > "$time_fresh"
cp "$repository_root/reference/time/time_provenance.json" "$time_output_dir/"
cp "$repository_root/reference/time/time_generator_provenance.json" "$time_output_dir/"
mv "$time_fresh" "$time_output_dir/time_vectors.ndjson"

# TDef golden observations and separate sanitizer diagnostics. Generate both
# before publishing either, preserving existing fixtures if a probe fails.
tdef_output_dir="$output_dir/tdef"
mkdir -p "$tdef_output_dir"
tdef_fresh=$(mktemp "$tdef_output_dir/.tdef_vectors.XXXXXX")
tdef_diag_fresh=$(mktemp "$tdef_output_dir/.tdef_diagnostics.XXXXXX")
trap 'rm -f "$tdef_fresh" "$tdef_diag_fresh"' EXIT
"$repository_root/reference/tdef/run_tdef_vector.sh" all > "$tdef_fresh"
"$repository_root/reference/tdef/run_tdef_vector.sh" --diagnostics > "$tdef_diag_fresh"
cp "$repository_root/reference/tdef/tdef_provenance.json" "$tdef_output_dir/"
cp "$repository_root/reference/tdef/tdef_generator_provenance.json" "$tdef_output_dir/"
mv "$tdef_fresh" "$tdef_output_dir/tdef_vectors.ndjson"
mv "$tdef_diag_fresh" "$tdef_output_dir/tdef_diagnostics.json"

# time_cc traces and isolated sanitizer and assertion diagnostics. Stage both
# outputs before publishing either.
time_cc_output_dir="$output_dir/time_cc"
mkdir -p "$time_cc_output_dir"
time_cc_fresh=$(mktemp "$time_cc_output_dir/.time_cc_vectors.XXXXXX")
time_cc_diag_fresh=$(mktemp "$time_cc_output_dir/.time_cc_diagnostics.XXXXXX")
trap 'rm -f "$time_cc_fresh" "$time_cc_diag_fresh"' EXIT
"$repository_root/reference/time_cc/run_time_cc_vector.sh" all > "$time_cc_fresh"
"$repository_root/reference/time_cc/run_time_cc_vector.sh" --diagnostics > "$time_cc_diag_fresh"
cp "$repository_root/reference/time_cc/time_cc_provenance.json" "$time_cc_output_dir/"
cp "$repository_root/reference/time_cc/time_cc_generator_provenance.json" "$time_cc_output_dir/"
mv "$time_cc_fresh" "$time_cc_output_dir/time_cc_vectors.ndjson"
mv "$time_cc_diag_fresh" "$time_cc_output_dir/time_cc_diagnostics.json"

# Standalone rate counters and isolated null-pointer diagnostics.
rate_ctr_output_dir="$output_dir/rate_ctr"
mkdir -p "$rate_ctr_output_dir"
rate_ctr_fresh=$(mktemp "$rate_ctr_output_dir/.rate_ctr_vectors.XXXXXX")
rate_ctr_diag_fresh=$(mktemp "$rate_ctr_output_dir/.rate_ctr_diagnostics.XXXXXX")
trap 'rm -f "$rate_ctr_fresh" "$rate_ctr_diag_fresh"' EXIT
"$repository_root/reference/rate_ctr/run_rate_ctr_vector.sh" all > "$rate_ctr_fresh"
"$repository_root/reference/rate_ctr/run_rate_ctr_vector.sh" --diagnostics > "$rate_ctr_diag_fresh"
cp "$repository_root/reference/rate_ctr/rate_ctr_provenance.json" "$rate_ctr_output_dir/"
cp "$repository_root/reference/rate_ctr/rate_ctr_generator_provenance.json" "$rate_ctr_output_dir/"
mv "$rate_ctr_fresh" "$rate_ctr_output_dir/rate_ctr_vectors.tsv"
mv "$rate_ctr_diag_fresh" "$rate_ctr_output_dir/rate_ctr_diagnostics.json"

# The five FSM families, each with its own fixtures and diagnostics.
for fsm_family in fsm_core fsm_timer fsm_tree fsm_registry fsm_shared; do
    fsm_output_dir="$output_dir/$fsm_family"
    mkdir -p "$fsm_output_dir"
    fsm_fresh=$(mktemp "$fsm_output_dir/.${fsm_family}_vectors.XXXXXX")
    fsm_diag_fresh=$(mktemp "$fsm_output_dir/.${fsm_family}_diagnostics.XXXXXX")
    trap 'rm -f "$fsm_fresh" "$fsm_diag_fresh"' EXIT
    "$repository_root/reference/fsm/run_${fsm_family}_vector.sh" all > "$fsm_fresh"
    "$repository_root/reference/fsm/run_${fsm_family}_vector.sh" --diagnostics > "$fsm_diag_fresh"
    cp "$repository_root/reference/fsm/${fsm_family}_provenance.json" "$fsm_output_dir/"
    cp "$repository_root/reference/fsm/${fsm_family}_generator_provenance.json" "$fsm_output_dir/"
    mv "$fsm_fresh" "$fsm_output_dir/${fsm_family}_vectors.tsv"
    mv "$fsm_diag_fresh" "$fsm_output_dir/${fsm_family}_diagnostics.json"
done

# Rate-counter groups and rollups; native timer evidence stays separate.
rate_ctr_group_output_dir="$output_dir/rate_ctr_group"
mkdir -p "$rate_ctr_group_output_dir"
rate_ctr_group_fresh=$(mktemp "$rate_ctr_group_output_dir/.vectors.XXXXXX")
rate_ctr_group_diag_fresh=$(mktemp "$rate_ctr_group_output_dir/.diagnostics.XXXXXX")
rate_ctr_group_native_fresh=$(mktemp "$rate_ctr_group_output_dir/.native.XXXXXX")
trap 'rm -f "$rate_ctr_group_fresh" "$rate_ctr_group_diag_fresh" "$rate_ctr_group_native_fresh"' EXIT
"$repository_root/reference/rate_ctr/run_rate_ctr_group_vector.sh" all > "$rate_ctr_group_fresh"
"$repository_root/reference/rate_ctr/run_rate_ctr_group_vector.sh" --diagnostics > "$rate_ctr_group_diag_fresh"
"$repository_root/reference/rate_ctr/run_rate_ctr_group_vector.sh" --native > "$rate_ctr_group_native_fresh"
cp "$repository_root/reference/rate_ctr/rate_ctr_group_provenance.json" "$rate_ctr_group_output_dir/"
cp "$repository_root/reference/rate_ctr/rate_ctr_group_generator_provenance.json" "$rate_ctr_group_output_dir/"
mv "$rate_ctr_group_fresh" "$rate_ctr_group_output_dir/rate_ctr_group_vectors.tsv"
mv "$rate_ctr_group_diag_fresh" "$rate_ctr_group_output_dir/rate_ctr_group_diagnostics.json"
mv "$rate_ctr_group_native_fresh" "$rate_ctr_group_output_dir/rate_ctr_group_native.tsv"

# Store the largest fixtures compressed. -n leaves out the name and timestamp, so
# the same C output always gives the same bytes.
for fixture in \
	bitvec/bitvec_adapters_vectors.json \
	bitvec/bitvec_buffers_vectors.json \
	bitvec/bitvec_operations_vectors.json \
	bits/bit_packing_ext_vectors.json \
	conv/conv_vectors.ndjson \
	crc/crc_generic_vectors.json \
	msgb/msgb_adapters_vectors.json \
	msgb/msgb_layers_vectors.json \
	msgb/msgb_resize_vectors.json \
	msgb/msgb_vectors.json; do
	gzip -9nf "$output_dir/$fixture"
done
