#!/usr/bin/env sh
# Writes the AMR fixture to standard output.
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
reference_dir=$(CDPATH= cd -- "$script_dir/../../../libosmocore-rs/libosmocore" && pwd)
# Verified against upstream d2886bf3e648284ec798947b87f70022cf64d643.
check_hash() {
    actual=$(sha256sum "$reference_dir/$1" | cut -d ' ' -f1)
    [ "$actual" = "$2" ] || { echo "C reference hash mismatch: $1" >&2; exit 1; }
}
check_hash src/codec/gsm690.c 7e33703530f6bcfe641db0f7255a6457cd8e4d762bd51910788be9e556d0d53f
check_hash include/osmocom/codec/codec.h 91ef51a72d7edc3ebf9c9892b2400902aaf92b1c03b914c932cde726bb3561ab
check_hash src/core/utils.c a5d9d5dc5e4ba23a746257d4b751a6d2dc721a245442be8161d37ceb952fdce4
check_hash include/osmocom/core/utils.h 3a66898c8a085693541404cf47a5d18588432fceae668609edcc0ae24219c70d
check_hash src/core/bits.c e4c2c4de0a7bd0a1d3cbe46a7135f388063c9466cd73e40655812847196389bc
check_hash include/osmocom/core/bits.h 922f568b46a84f36a2c6208308a71ceb505088b217e7105f254725f029c297f7
check_hash src/core/prbs.c a9cb5d26dd3babf6340f81f8dbea27167f591f0a6db00ae08d600531ee7b15d8
check_hash include/osmocom/core/prbs.h 0082cc6950871bebec1c3f71c10fe3bc4e00117381b892e0ab095c90529ec9d1
check_hash tests/codec/codec_test.c 2064f620453f4184180d7d0326b50b67f1bbae98191df22c9c93e5c130390412
check_hash tests/codec/codec_test.ok dec1a54f6d50209d0abd36488a09101b0700f5a9d7891d890eb38a23100936af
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
binary=$(mktemp "${TMPDIR:-/tmp}/amr-vector.XXXXXX")
trap 'rm -f "$binary"' EXIT HUP INT TERM

cc -std=gnu11 -O1 -Wall -Wextra -Werror -isystem "$reference_dir/include" \
    "$script_dir/amr_vector.c" "$codec/libosmocodec.so" "$core/libosmocore.so" \
    -Wl,-rpath,"$LD_LIBRARY_PATH" -o "$binary"

"$binary"
