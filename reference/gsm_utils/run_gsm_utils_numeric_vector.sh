#!/usr/bin/env sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
reference_dir=$(CDPATH= cd -- "$script_dir/../../../libosmocore-rs/libosmocore" && pwd)
# Verified against upstream d2886bf3e648284ec798947b87f70022cf64d643.
check_hash() {
    actual=$(sha256sum "$reference_dir/$1" | cut -d ' ' -f1)
    [ "$actual" = "$2" ] || { echo "C reference hash mismatch: $1" >&2; exit 1; }
}
check_hash src/gsm/gsm_utils.c ec10411b4a13c25fa0c12350788224fae648a94e630796d255c0c62ba00ef99a
check_hash include/osmocom/gsm/gsm_utils.h b170bcb8c9b77ffca5674fa8c37e98d477a915a57c53612ae2fb22da80ae1ff2
check_hash include/osmocom/gsm/gsm0502.h 8d4a3d87207a5a00c82cde350a97183b2618788b5e01ed7f922ce83a2a2ba3ee
check_hash include/osmocom/core/utils.h 3a66898c8a085693541404cf47a5d18588432fceae668609edcc0ae24219c70d
check_hash tests/gsm0408/gsm0408_test.c 098846aa204756b82d6598d26d74c94f8868c7edf7881e76ee6dabf6480872f9
check_hash tests/gsm0408/gsm0408_test.ok bd592adc0957b3a6386c94c29d167d7a6d554aca34b92bb28c474a64b56d21c4
make -C "$reference_dir/src/core" >/dev/null
make -C "$reference_dir/src/gsm" >/dev/null
core="$reference_dir/src/core/.libs/libosmocore.so"
gsm="$reference_dir/src/gsm/.libs/libosmogsm.so"
# shellcheck disable=SC2015  # The block is meant to run if either test fails.
[ -f "$core" ] && [ -f "$gsm" ] || { echo 'Canonical C library is unavailable' >&2; exit 1; }
export LD_LIBRARY_PATH="$reference_dir/src/gsm/.libs:$reference_dir/src/core/.libs"
export LD_PRELOAD=
binary=$(mktemp "${TMPDIR:-/tmp}/gsm-utils-numeric-vector.XXXXXX")
trap 'rm -f "$binary"' EXIT HUP INT TERM

cc -std=gnu11 -Wall -Wextra -Werror \
	-isystem "$reference_dir/include" \
	"$script_dir/gsm_utils_numeric_vector.c" \
	"$gsm" "$core" \
	-Wl,-rpath,"$reference_dir/src/gsm/.libs:$reference_dir/src/core/.libs" \
	-o "$binary"

"$binary" "$reference_dir/tests/gsm0408/gsm0408_test.ok"
