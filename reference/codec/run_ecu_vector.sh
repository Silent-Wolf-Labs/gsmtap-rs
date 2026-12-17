#!/usr/bin/env sh
# Writes the FR error concealment fixture to standard output.
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
reference_dir=$(CDPATH= cd -- "$script_dir/../../../libosmocore-rs/libosmocore" && pwd)
# Verified against upstream d2886bf3e648284ec798947b87f70022cf64d643.
check_hash() {
    actual=$(sha256sum "$reference_dir/$1" | cut -d ' ' -f1)
    [ "$actual" = "$2" ] || { echo "C reference hash mismatch: $1" >&2; exit 1; }
}
check_hash src/codec/ecu.c 6a92ace14f00145815be6613169c527f647e09ae0aa63707132a2e49fd1ad973
check_hash src/codec/ecu_fr.c db6ea6cc1a3fbf76279bc181a60b85f7ededac7842276ea7053059b63651eb1d
check_hash include/osmocom/codec/ecu.h 084e7d8afc135d35bd72ac2d2f0287e9ca1d9a71354b1a12fa49d7faaa751ce5
check_hash src/codec/gsm610.c 9af0f9acda81224d3a066980bc82ab034be8b3afcea1642829b013b6b41f6f85
check_hash include/osmocom/codec/codec.h 91ef51a72d7edc3ebf9c9892b2400902aaf92b1c03b914c932cde726bb3561ab
check_hash src/core/utils.c a5d9d5dc5e4ba23a746257d4b751a6d2dc721a245442be8161d37ceb952fdce4
check_hash include/osmocom/core/utils.h 3a66898c8a085693541404cf47a5d18588432fceae668609edcc0ae24219c70d
check_hash src/core/bits.c e4c2c4de0a7bd0a1d3cbe46a7135f388063c9466cd73e40655812847196389bc
check_hash include/osmocom/core/bits.h 922f568b46a84f36a2c6208308a71ceb505088b217e7105f254725f029c297f7
check_hash src/core/prbs.c a9cb5d26dd3babf6340f81f8dbea27167f591f0a6db00ae08d600531ee7b15d8
check_hash include/osmocom/core/prbs.h 0082cc6950871bebec1c3f71c10fe3bc4e00117381b892e0ab095c90529ec9d1
check_hash tests/codec/codec_ecu_fr_test.ok 2bd124c3c759741ac9e02a97bfb0fda526cfc6511f1ef74fa3db850104c3a08e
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
work=$(mktemp -d "${TMPDIR:-/tmp}/ecu-vector.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

cc -std=gnu11 -O1 -Wall -Wextra -Werror -isystem "$reference_dir/include" \
    "$script_dir/ecu_vector.c" "$codec/libosmocodec.so" "$core/libosmocore.so" \
    -Wl,-rpath,"$LD_LIBRARY_PATH" -o "$work/ecu-vector"

"$work/ecu-vector" "$reference_dir/tests/codec/codec_ecu_fr_test.ok"
