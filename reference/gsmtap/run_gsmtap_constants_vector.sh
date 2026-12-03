#!/usr/bin/env sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
reference_dir=$(CDPATH= cd -- "$script_dir/../../../libosmocore-rs/libosmocore" && pwd)
# Verified against upstream d2886bf3e648284ec798947b87f70022cf64d643.
header_hash=$(sha256sum "$reference_dir/include/osmocom/core/gsmtap.h" | cut -d ' ' -f1)
[ "$header_hash" = 63e8ae1de485f6750febe6c2ef94edf2887cf762b44b3b5ec5fd68f27dba122c ] || {
    echo 'C reference hash mismatch: include/osmocom/core/gsmtap.h' >&2
    exit 1
}
binary=$(mktemp "${TMPDIR:-/tmp}/gsmtap-constants-vector.XXXXXX")
trap 'rm -f "$binary"' EXIT HUP INT TERM

# The constants are macros, so the harness needs only the header.
cc -std=c11 -Wall -Wextra -Werror \
	-isystem "$reference_dir/include" \
	"$script_dir/gsmtap_constants_vector.c" \
	-o "$binary"

"$binary"
