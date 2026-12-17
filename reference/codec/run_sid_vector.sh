#!/usr/bin/env sh
# Writes the FR, EFR and HR SID fixture to standard output.
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
reference_dir=$(CDPATH= cd -- "$script_dir/../../../libosmocore-rs/libosmocore" && pwd)
# Verified against upstream d2886bf3e648284ec798947b87f70022cf64d643.
check_hash() {
    actual=$(sha256sum "$reference_dir/$1" | cut -d ' ' -f1)
    [ "$actual" = "$2" ] || { echo "C reference hash mismatch: $1" >&2; exit 1; }
}
check_hash src/codec/gsm610.c 9af0f9acda81224d3a066980bc82ab034be8b3afcea1642829b013b6b41f6f85
check_hash src/codec/gsm660.c edea11ed6c5f0d6bb3d72390b1f42eba5f737f1eb3d269c5f4ecfba54f6a917c
check_hash src/codec/gsm620.c 8365cb5257d5ba34ef7ff631a0a754952b429fa4d9cc91411640c828f2dfb871
check_hash src/codec/hr_sid_class.c 6c52cc089c261d20a8c8bff0b29abb40361975cfc29917691e201f71850b81d1
check_hash include/osmocom/codec/codec.h 91ef51a72d7edc3ebf9c9892b2400902aaf92b1c03b914c932cde726bb3561ab
check_hash include/osmocom/codec/gsm610_bits.h ee3fd0a5ce1b2facaa5f2ee3752229f893e2ad586b3cd6029718fbc66ec41412
check_hash src/core/bitvec.c 789ef706bc0c71f497400f831e920c9efad324dfaea99b13292fca717b4f480e
check_hash include/osmocom/core/bitvec.h db895f6eb8bfada1d6764248d122128b0a0bb530ec5f4a198953f56f223215b6
check_hash src/core/utils.c a5d9d5dc5e4ba23a746257d4b751a6d2dc721a245442be8161d37ceb952fdce4
check_hash include/osmocom/core/utils.h 3a66898c8a085693541404cf47a5d18588432fceae668609edcc0ae24219c70d
check_hash src/core/bits.c e4c2c4de0a7bd0a1d3cbe46a7135f388063c9466cd73e40655812847196389bc
check_hash include/osmocom/core/bits.h 922f568b46a84f36a2c6208308a71ceb505088b217e7105f254725f029c297f7
check_hash src/core/prbs.c a9cb5d26dd3babf6340f81f8dbea27167f591f0a6db00ae08d600531ee7b15d8
check_hash include/osmocom/core/prbs.h 0082cc6950871bebec1c3f71c10fe3bc4e00117381b892e0ab095c90529ec9d1
check_hash tests/codec/codec_test.ok dec1a54f6d50209d0abd36488a09101b0700f5a9d7891d890eb38a23100936af
check_hash tests/codec/codec_fr_sid_test.in 73a3ba43ec3458e6c1567219108e4d4b9f5a1e441042fbf95ea1abce391e87ec
check_hash tests/codec/codec_fr_sid_test.ok 20605cadcb3abb22d7c8844044fa9c0829f299e19bce2894bccb7332c8431a4d
check_hash tests/codec/codec_efr_sid_test.in 8a17c9ad72ea97343c33f99784adfb4c67de9258cc4725af780cede7580c72dd
check_hash tests/codec/codec_efr_sid_test.ok f1cac39880865f14aed63a9528db035659316caa6e23cb3bad4f4c4e640afece
check_hash tests/codec/codec_hr_sid_test.in ba9bc641124191c2966563031708a7fff4d8af2bf490dcc4d2e1ea6b89446f11
check_hash tests/codec/codec_hr_sid_test.ok d7b52aeae6f26bc70351c5ca3fcd172c3ec6d4ab8c0c4520781a17fab0382c9e
for directory in core codec; do
    make -C "$reference_dir/src/$directory" >/dev/null
done
core="$reference_dir/src/core/.libs"
codec="$reference_dir/src/codec/.libs"
for library in "$core/libosmocore.so" "$codec/libosmocodec.so"; do
    [ -f "$library" ] || { echo 'Canonical C library is unavailable' >&2; exit 1; }
done
export LD_LIBRARY_PATH="$codec:$core"
export LD_PRELOAD=
work=$(mktemp -d "${TMPDIR:-/tmp}/sid-vector.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

# Every name of enum gsm610_rtp_bit_offsets, in the header's order.
grep -Eo '^[[:space:]]*GSM610_RTP_[A-Z0-9_]+' "$reference_dir/include/osmocom/codec/gsm610_bits.h" |
    sed 's/^[[:space:]]*\(.*\)$/OFFSET(\1)/' >"$work/offsets.h"

cc -std=gnu11 -O1 -Wall -Wextra -Werror -isystem "$reference_dir/include" \
    -DGSM610_OFFSETS="\"$work/offsets.h\"" -include osmocom/codec/gsm610_bits.h \
    "$script_dir/sid_vector.c" "$codec/libosmocodec.so" "$core/libosmocore.so" \
    -Wl,-rpath,"$LD_LIBRARY_PATH" -o "$work/sid-vector"

tests="$reference_dir/tests/codec"
"$work/sid-vector" "$tests/codec_fr_sid_test.in" "$tests/codec_fr_sid_test.ok" \
    "$tests/codec_efr_sid_test.in" "$tests/codec_efr_sid_test.ok" \
    "$tests/codec_hr_sid_test.in" "$tests/codec_hr_sid_test.ok" "$tests/codec_test.ok"
