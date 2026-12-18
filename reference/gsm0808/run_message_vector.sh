#!/usr/bin/env sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
reference_dir=$(CDPATH= cd -- "$script_dir/../../../libosmocore-rs/libosmocore" && pwd)
# Verified against upstream d2886bf3e648284ec798947b87f70022cf64d643.
check_hash() {
    actual=$(sha256sum "$reference_dir/$1" | cut -d ' ' -f1)
    [ "$actual" = "$2" ] || { echo "C reference hash mismatch: $1" >&2; exit 1; }
}
check_hash src/gsm/gsm0808_utils.c 037f47d4371fab45dcac1584a7eb328d0dd8748d3bf8b6bc81031e4a103cde28
check_hash src/gsm/gsm0808.c e70fdfd9f18cad6f020cafa207686215ccd6215dead3c8ff98dd9e1b5e0b9153
check_hash src/gsm/gsm29205.c d71b510cbf152b5662b1eebac44f4bffa7a64b007978e662ce1413a59a91f4ef
check_hash include/osmocom/gsm/gsm29205.h 8a504c00685103b185a22906e416a62b2231458050ebf5a17a2815f32887cf84
check_hash include/osmocom/gsm/protocol/gsm_04_08.h 8799d20120540fb105c9d61e93eaa0e3f5c948549f58834e8a602a73f6ce55bc
check_hash include/osmocom/gsm/tlv.h 2b932ecf8be07c0edee1fc85cb52605baea2fbcf7ffd2617a5244b7d9c16428f
check_hash src/gsm/gsm48.c 9c9bd8925a06cc5d3fc607e5667cc9056793280f190c76e3af810d568a0477c1
check_hash src/gsm/gsm23003.c efdfebf096071e8b24fa51c4acce6cdefc4b71824ccfb993fd703955e70e6f16
check_hash include/osmocom/gsm/gsm0808.h bef3c799463cf1d68302bac9dff0a59c6afbf7565ff39ee142b8ff735670caae
check_hash include/osmocom/core/bit16gen.h 927d65fa34c9cc59cf777fadabea4a7d370f934eebf85f24c0c25a540a8df895
check_hash include/osmocom/core/bit32gen.h dac4631b3a38d3fba61af5c739cf1823d2a5cd2f460a511aeef04412601a4cf0
check_hash src/core/msgb.c eaf5f2fe4f3cfa3cf44de33d5c47804990e120e5ab8f8d17e797bd08af437ee1
check_hash src/core/utils.c a5d9d5dc5e4ba23a746257d4b751a6d2dc721a245442be8161d37ceb952fdce4
check_hash include/osmocom/gsm/gsm0808_utils.h bcb00db54f2af9b7a9b1a14ea044acaf6ee6b500067dbb4c245421944df65450
check_hash include/osmocom/gsm/protocol/gsm_08_08.h c439109a56aa97a3475e1b20b17c052189096fb858296db8985df506c6259669
check_hash include/osmocom/core/msgb.h 26ab5bf78406a29d60d8079ae5516b553234b433aec100c958cdc50bb80f5f4a
check_hash include/osmocom/core/utils.h 3a66898c8a085693541404cf47a5d18588432fceae668609edcc0ae24219c70d
check_hash tests/gsm0808/gsm0808_test.c 282a24bd630ded81c76048d6f0b54477044e30e991ac00ade44c8665cb5a7a06
check_hash tests/gsm0808/gsm0808_test.ok 839b5c760e9ae9ecc6680ff513314a0c8b705b4b6815d6b20186505f43bba4ec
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
binary=$(mktemp "${TMPDIR:-/tmp}/gsm0808-message-vector.XXXXXX")
trap 'rm -f "$binary"' EXIT HUP INT TERM

cc -std=gnu11 -Wall -Wextra -Werror \
	-isystem "$reference_dir/include" -isystem "$reference_dir/tests/gsm0808" \
	"$script_dir/message_vector.c" \
	"$gsm" "$core" -ltalloc \
	-Wl,-rpath,"$libs" \
	-o "$binary"

"$binary" "$reference_dir/tests/gsm0808/gsm0808_test.ok"
