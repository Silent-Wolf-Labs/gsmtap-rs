#!/usr/bin/env sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
reference_dir=$(CDPATH= cd -- "$script_dir/../../../libosmocore-rs/libosmocore" && pwd)
# Verified against upstream d2886bf3e648284ec798947b87f70022cf64d643.
check_hash() {
    actual=$(sha256sum "$reference_dir/$1" | cut -d ' ' -f1)
    [ "$actual" = "$2" ] || { echo "C reference hash mismatch: $1" >&2; exit 1; }
}
check_hash src/gsm/gsm23236.c 9f4a4080200bf8fa7fee7b37066edcc90191cf30a16ef28f245c50c23d7a3b75
check_hash include/osmocom/gsm/gsm23236.h 481a21941c6403d6f7fe3a32c72f5a23ee75ad7fa9bdccd3478258875b822d0a
check_hash src/core/utils.c a5d9d5dc5e4ba23a746257d4b751a6d2dc721a245442be8161d37ceb952fdce4
check_hash include/osmocom/core/utils.h 3a66898c8a085693541404cf47a5d18588432fceae668609edcc0ae24219c70d
check_hash include/osmocom/core/linuxlist.h a57fb15ed2a9f026b4841aceaae7bcbfad282367f8530035bd0ea11fbcaf6016
check_hash tests/gsm23236/gsm23236_test.c c081f94c8976dd6dddc1c389e50bc7ab8f626c9786e7123418ee1b9d4c3a98b8
check_hash tests/gsm23236/gsm23236_test.ok 1e0efd61e83a96fc970fb7c6802d0587337600b78033e84b2b1ce2564f9b0000
make -C "$reference_dir/src/core" >/dev/null
make -C "$reference_dir/src/isdn" >/dev/null
make -C "$reference_dir/src/gsm" >/dev/null
core="$reference_dir/src/core/.libs/libosmocore.so"
gsm="$reference_dir/src/gsm/.libs/libosmogsm.so"
# shellcheck disable=SC2015  # The block is meant to run if either test fails.
[ -f "$core" ] && [ -f "$gsm" ] || { echo 'Canonical C library is unavailable' >&2; exit 1; }
libs="$reference_dir/src/gsm/.libs:$reference_dir/src/isdn/.libs:$reference_dir/src/core/.libs"
export LD_LIBRARY_PATH="$libs"
export LD_PRELOAD=
binary=$(mktemp "${TMPDIR:-/tmp}/gsm23236-vector.XXXXXX")
trap 'rm -f "$binary"' EXIT HUP INT TERM

cc -std=gnu11 -Wall -Wextra -Werror \
	-isystem "$reference_dir/include" \
	"$script_dir/gsm23236_vector.c" \
	"$gsm" "$core" -ltalloc \
	-Wl,-rpath,"$libs" \
	-o "$binary"

"$binary" "$reference_dir/tests/gsm23236/gsm23236_test.ok"
