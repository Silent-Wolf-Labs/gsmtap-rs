#!/usr/bin/env sh
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
reference_dir=$(CDPATH= cd -- "$script_dir/../../../libosmocore-rs/libosmocore" && pwd)
# Verified against upstream d2886bf3e648284ec798947b87f70022cf64d643.
check_hash() {
    actual=$(sha256sum "$reference_dir/$1" | cut -d ' ' -f1)
    [ "$actual" = "$2" ] || { echo "C reference hash mismatch: $1" >&2; exit 1; }
}
check_hash src/gsm/bssmap_le.c f4b7117809eebc84aa8fa204313f85f420661cbe794d389e561ef8e072664af3
check_hash src/gsm/bsslap.c d9ee5792c48744df8f0930b6c84723d6c7ef7a0012fb13fa6149d7881f62ca3a
check_hash src/gsm/gad.c 09f0670d63f3cd8295296d362db8efa3093cc24e9493a708d88e1b1d5dbdd824
check_hash src/gsm/gsm0808.c e70fdfd9f18cad6f020cafa207686215ccd6215dead3c8ff98dd9e1b5e0b9153
check_hash src/gsm/gsm0808_utils.c 037f47d4371fab45dcac1584a7eb328d0dd8748d3bf8b6bc81031e4a103cde28
check_hash src/gsm/gsm48.c 9c9bd8925a06cc5d3fc607e5667cc9056793280f190c76e3af810d568a0477c1
check_hash src/gsm/gsm23003.c efdfebf096071e8b24fa51c4acce6cdefc4b71824ccfb993fd703955e70e6f16
check_hash src/gsm/tlv_parser.c 8e00834d2e87e36a73bc5c6b3b70f537d4c1eb3828ba2b19745fc79b28f9098d
check_hash src/gsm/libosmogsm.map 773004bcffc1f8e5cc008769ee5d5cb40afc58da5ff946935e28aa2479adb55e
check_hash include/osmocom/gsm/bssmap_le.h 06353eb29ad6b3d97f7484cc888fda2e4f50a2c5a914b39ad6143d6b784e4669
check_hash include/osmocom/gsm/bsslap.h bde413c1d3a4b2b533b4359eb7ea995d8a956462d450ed63a3f80ca7ffd2cd59
check_hash include/osmocom/gsm/gad.h 64ee960c69ef37f0a3b5c5e2e09585fe726ca804b6d4c480119fc0e3a2ee5063
check_hash include/osmocom/gsm/gsm0808.h bef3c799463cf1d68302bac9dff0a59c6afbf7565ff39ee142b8ff735670caae
check_hash include/osmocom/gsm/gsm0808_utils.h bcb00db54f2af9b7a9b1a14ea044acaf6ee6b500067dbb4c245421944df65450
check_hash include/osmocom/gsm/gsm48.h 578039a3cdfdfecafc4c2ef753d4ab678e05d30ae79d3aa95116919256e74cc2
check_hash include/osmocom/gsm/protocol/gsm_49_031.h 8cc0c29c9cbad4ef04faf13fa4bebd2eaef3b085f7767f8d3a128ae7194c8783
check_hash include/osmocom/gsm/protocol/gsm_48_071.h b51073e05307d50bf9d79a6bccff248ff00f777fcff46f9d3bafbf27c159ba07
check_hash include/osmocom/gsm/protocol/gsm_23_032.h 209e7f43dd985a7790e49f3ecbffda9591c47dbc5d9abab160bcc548552dcfce
check_hash include/osmocom/gsm/protocol/gsm_08_08.h c439109a56aa97a3475e1b20b17c052189096fb858296db8985df506c6259669
check_hash include/osmocom/gsm/protocol/gsm_04_08.h 8799d20120540fb105c9d61e93eaa0e3f5c948549f58834e8a602a73f6ce55bc
check_hash include/osmocom/gsm/tlv.h 2b932ecf8be07c0edee1fc85cb52605baea2fbcf7ffd2617a5244b7d9c16428f
check_hash include/osmocom/core/bit16gen.h 927d65fa34c9cc59cf777fadabea4a7d370f934eebf85f24c0c25a540a8df895
check_hash include/osmocom/core/bit32gen.h dac4631b3a38d3fba61af5c739cf1823d2a5cd2f460a511aeef04412601a4cf0
check_hash include/osmocom/core/msgb.h 26ab5bf78406a29d60d8079ae5516b553234b433aec100c958cdc50bb80f5f4a
check_hash include/osmocom/core/utils.h 3a66898c8a085693541404cf47a5d18588432fceae668609edcc0ae24219c70d
check_hash src/core/msgb.c eaf5f2fe4f3cfa3cf44de33d5c47804990e120e5ab8f8d17e797bd08af437ee1
check_hash src/core/utils.c a5d9d5dc5e4ba23a746257d4b751a6d2dc721a245442be8161d37ceb952fdce4
check_hash tests/bssmap_le/bssmap_le_test.c 674c740ddc842e3c75d918fba5a26513ea44930eb9c4c67cf26b5de4c7c67652
check_hash tests/bssmap_le/bssmap_le_test.ok 197ca6d4c66b68952651433bfd66ba67c55f30e45f27d4fd9d9e0d6ddced9f37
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
work=$(mktemp -d "${TMPDIR:-/tmp}/bssmap-le-vector.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

# Upstream's own test has to pass with this library.
cc -std=gnu11 -w \
	-isystem "$reference_dir/include" \
	"$reference_dir/tests/bssmap_le/bssmap_le_test.c" \
	"$gsm" "$core" -ltalloc \
	-Wl,-rpath,"$libs" \
	-o "$work/upstream"
"$work/upstream" >"$work/upstream.out"
cmp "$work/upstream.out" "$reference_dir/tests/bssmap_le/bssmap_le_test.ok" >&2

cc -std=gnu11 -Wall -Wextra -Werror \
	-isystem "$reference_dir/include" \
	"$script_dir/bssmap_le_vector.c" \
	"$gsm" "$core" -ltalloc \
	-Wl,-rpath,"$libs" \
	-o "$work/vector"
"$work/vector"
