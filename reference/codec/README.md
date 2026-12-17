# Speech codec reference

`amr_vector.c` calls the public AMR API of `libosmocodec` (`gsm690.c`, declared in
`osmocom/codec/codec.h`) directly. It writes NDJSON: a metadata line, followed by one
record per table or call. Every destination starts as `0xa5` (`0xa5a5` for 16-bit
parameters) and is recorded whole, with four guard bytes or words past the longest
frame, so positions C leaves alone show.

## AMR

The harness records:

- the eight `gsm690_*_bitorder` tables, `gsm690_bitlength`, `osmo_amr_sbits_per_mode`,
  `osmo_amr_params_per_mode` and the eight `osmo_amr_dhf_*` decoder homing frames;
- `osmo_amr_type_name()` and `osmo_amr_is_speech()` for frame types -1 to 16 and 255;
- `osmo_amr_s_to_d()` and `osmo_amr_d_to_s()` for each mode on PRBS, all-one and
  alternating bits, each homing frame's s-bits, an `n_bits` of 0, 1, half the frame, one
  short and one long, and modes outside 0 to 7;
- `osmo_amr_param_to_sbits()` and `osmo_amr_sbits_to_param()` for each speech mode and
  SID on the homing frames, all-one parameters and bits, PRBS values, and invalid modes;
- `osmo_amr_rtp_enc()` for every CMR from 0 to 16 and 255, every frame type from -1 to 16
  with each Q bit, and Q values 0 to 3;
- `osmo_amr_rtp_dec()` for each frame type at payload lengths from 0 to one past its
  frame, SID frames with each STI and mode indication (built least significant bit first,
  as 3GPP TS 26.101 4.2.3 specifies), short SID payloads, compound payloads, the Q and
  ToC padding bits, each CMR, a NULL payload, a negative length and NULL outputs. The
  decoder's outputs start at values C never writes, so untouched outputs show.

Inputs come from the C library's PRBS15, restarted for each input.

It also replays upstream's `test_sid_dec()` and `test_amr_rt()` from
`tests/codec/codec_test.c`, from safe backing storage where upstream's test reads
uninitialized bytes. The fixture reader checks those records against
`tests/codec/codec_test.ok`.

## Fixtures

`tests/vectors/codec/amr_vectors.ndjson` is read by `tests/support/codec_amr_fixture.rs`,
which pins an FNV-1a fingerprint of the file and checks the sections, fields, provenance
and buffer contract: tables are consistent with each other, outputs are unpacked bits
with untouched guards, a failed call leaves its destination and outputs alone, and the
RTP encoder writes only the header.

## Provenance

The runner checks the hashes of `src/codec/gsm690.c`, `include/osmocom/codec/codec.h`,
`src/core/utils.c`, `include/osmocom/core/utils.h`, `src/core/bits.c`,
`include/osmocom/core/bits.h`, `src/core/prbs.c`, `include/osmocom/core/prbs.h`,
`tests/codec/codec_test.c` and `tests/codec/codec_test.ok`, verified byte-for-byte
against upstream revision `d2886bf3e648284ec798947b87f70022cf64d643`. It builds the
checkout's `src/core` and `src/codec` and links against those libraries.

## Checking

```bash
./reference/codec/run_amr_vector.sh | cmp - tests/vectors/codec/amr_vectors.ndjson
```
