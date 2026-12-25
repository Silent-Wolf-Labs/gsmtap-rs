#!/usr/bin/env sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
reference_dir=$(CDPATH= cd -- "$script_dir/../../../libosmocore-rs/libosmocore" && pwd)
# Verified against upstream d2886bf3e648284ec798947b87f70022cf64d643.
check_hash() {
    actual=$(sha256sum "$reference_dir/$1" | cut -d ' ' -f1)
    [ "$actual" = "$2" ] || { echo "C reference hash mismatch: $1" >&2; exit 1; }
}
check_hash src/gsm/bsslap.c d9ee5792c48744df8f0930b6c84723d6c7ef7a0012fb13fa6149d7881f62ca3a
check_hash src/gsm/tlv_parser.c 8e00834d2e87e36a73bc5c6b3b70f537d4c1eb3828ba2b19745fc79b28f9098d
check_hash src/gsm/libosmogsm.map 773004bcffc1f8e5cc008769ee5d5cb40afc58da5ff946935e28aa2479adb55e
check_hash include/osmocom/gsm/bsslap.h bde413c1d3a4b2b533b4359eb7ea995d8a956462d450ed63a3f80ca7ffd2cd59
check_hash include/osmocom/gsm/protocol/gsm_48_071.h b51073e05307d50bf9d79a6bccff248ff00f777fcff46f9d3bafbf27c159ba07
check_hash include/osmocom/gsm/protocol/gsm_49_031.h 8cc0c29c9cbad4ef04faf13fa4bebd2eaef3b085f7767f8d3a128ae7194c8783
check_hash include/osmocom/gsm/protocol/gsm_04_08.h 8799d20120540fb105c9d61e93eaa0e3f5c948549f58834e8a602a73f6ce55bc
check_hash include/osmocom/gsm/tlv.h 2b932ecf8be07c0edee1fc85cb52605baea2fbcf7ffd2617a5244b7d9c16428f
check_hash include/osmocom/core/bit16gen.h 927d65fa34c9cc59cf777fadabea4a7d370f934eebf85f24c0c25a540a8df895
check_hash include/osmocom/core/msgb.h 26ab5bf78406a29d60d8079ae5516b553234b433aec100c958cdc50bb80f5f4a
check_hash include/osmocom/core/utils.h 3a66898c8a085693541404cf47a5d18588432fceae668609edcc0ae24219c70d
check_hash src/core/msgb.c eaf5f2fe4f3cfa3cf44de33d5c47804990e120e5ab8f8d17e797bd08af437ee1
check_hash src/core/utils.c a5d9d5dc5e4ba23a746257d4b751a6d2dc721a245442be8161d37ceb952fdce4
check_hash tests/bsslap/bsslap_test.c 701129b1f9235969773a2299a30f7392d6f3460f227e76e12c41c9175f40bb36
check_hash tests/bsslap/bsslap_test.ok e52fec671b2ba13409e245875f001bda2bcb8b58303450dc1af9d1a2f6f682e5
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
work=$(mktemp -d "${TMPDIR:-/tmp}/bsslap-vector.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

# Upstream's own test has to pass with this library.
cc -std=gnu11 -w \
	-isystem "$reference_dir/include" \
	"$reference_dir/tests/bsslap/bsslap_test.c" \
	"$gsm" "$core" -ltalloc \
	-Wl,-rpath,"$libs" \
	-o "$work/upstream"
"$work/upstream" >"$work/upstream.out"
cmp "$work/upstream.out" "$reference_dir/tests/bsslap/bsslap_test.ok" >&2

cc -std=gnu11 -Wall -Wextra -Werror \
	-isystem "$reference_dir/include" \
	"$script_dir/bsslap_vector.c" \
	"$gsm" "$core" -ltalloc \
	-Wl,-rpath,"$libs" \
	-o "$work/vector"
"$work/vector"
