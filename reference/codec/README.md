# Speech codec reference

Three harnesses call the public API of `libosmocodec`, declared in `osmocom/codec/codec.h`
and `osmocom/codec/ecu.h`, directly: `amr_vector.c` for AMR (`gsm690.c`), `sid_vector.c`
for FR, EFR and HR comfort noise (`gsm610.c`, `gsm660.c`, `gsm620.c` and
`hr_sid_class.c`) and `ecu_vector.c` for error concealment (`ecu.c` and `ecu_fr.c`). Each
writes NDJSON: a metadata line, followed by one record per frame, table or call. Every
destination starts as `0xa5` (`0xa5a5` for 16-bit parameters) and is recorded whole, with
four guard bytes or words past the frame, the longest one for AMR, so positions C leaves
alone show.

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

## FR, EFR and HR comfort noise

`sid_vector.c` finds each codec's SID field by flipping one bit of a perfect SID frame at
a time and asking the codec's own check; the perfect frames come from C's resets of its
silence and homing frames. It records:

- `osmo_gsm611_silence_frame`, `osmo_gsm620_silence_frame`, `osmo_gsm620_homing_frame`,
  `osmo_gsm660_homing_frame` and the names and values of `enum gsm610_rtp_bit_offsets`,
  which the runner lists from `gsm610_bits.h`;
- `osmo_fr_check_sid()`, `osmo_efr_check_sid()` and `osmo_hr_check_sid()` with
  `osmo_*_sid_classify()` on each SID frame with one bit flipped, with the first 2 to all
  bits of its SID field flipped, with every bit outside the field flipped too, and on PRBS,
  all-zero, all-one, silence and homing frames. HR is classified with and without BCI;
- `osmo_hr_sid_classify()` with zeros among class 1 and class 2 bits around each
  threshold, in frames read as voiced and unvoiced, and its `bfi_from_bci` output when
  NULL, false or already true;
- the checks at each payload length from 0 to one past the frame, and FR and EFR with each
  signature;
- `osmo_*_sid_reset()` and `osmo_fr_sid_preen()` and `osmo_efr_sid_preen()` on PRBS,
  all-zero and all-one frames and on SID frames with 0 to 3 errors.

It replays upstream's `codec_fr_sid_test`, `codec_efr_sid_test` and `codec_hr_sid_test`
inputs, and the FR and HR SID checks of `codec_test`, and fails unless each result matches
the `.ok` file. HR inputs are converted from the TI DSP format with the public
`gsm620_*_bitorder` tables, as upstream's test does.

## Error concealment

`ecu_vector.c` records whether `osmo_ecu_init()` creates an ECU for each codec; only full
rate has one. Then it records sequences. Each starts a new ECU with a `sequence` record and
lists every `osmo_ecu_frame_in()` (`in`) and `osmo_ecu_frame_out()` (`out`) call in order,
with `osmo_ecu_is_dtx_pause()` after it (`dtx`):

- `no_input`, and `speech_loss` with 20 frames lost after a speech frame, for block
  amplitudes that are equal, unequal, and at and around the muting step of 4;
- `speech_recovery`: several losses in one call, over which the random grid positions
  carry on;
- `sid_loss` past the end of muting for six block amplitudes, `sid_repair` with a bit
  error, `sid_updates` with new SID frames before, during and after the 48th lost frame,
  and `speech_pause_speech`;
- `invalid_sid_*`: an invalid SID frame during comfort noise, as the first frame, during
  and after muting, and after speech;
- `ignored`: frames with `bfi` set, of other lengths and with each other signature.

Speech frames are cut from PRBS15 with the signature and block amplitudes set, and SID
frames are made from them with `osmo_fr_sid_reset()`.

It replays the two sequences of upstream's `codec_ecu_fr_test` that use the ECU API,
reading inputs and outputs from its `.ok` file, and fails unless each output matches. The
deprecated `osmo_ecu_fr_reset()` and `osmo_ecu_fr_conceal()` and the plugin hook
`osmo_ecu_register()` aren't recorded, as osmocore-rs leaves them out.

## Fixtures

`tests/vectors/codec/amr_vectors.ndjson` is read by `tests/support/codec_amr_fixture.rs`,
which pins an FNV-1a fingerprint of the file and checks the sections, fields, provenance
and buffer contract: tables are consistent with each other, outputs are unpacked bits
with untouched guards, a failed call leaves its destination and outputs alone, and the
RTP encoder writes only the header.

`tests/vectors/codec/sid_vectors.ndjson` is read by `tests/support/codec_sid_fixture.rs`,
which likewise pins the fingerprint and checks the sections, fields and provenance: frame
lengths, BCI results for HR only, a perfect SID frame classified as valid,
`bfi_from_bci` never cleared, resets and preening that stay within the frame, a rejected
frame left untouched, and upstream's records in its order.

`tests/vectors/codec/ecu_vectors.ndjson` is read by `tests/support/codec_ecu_fixture.rs`,
which pins the fingerprint and checks the fields, provenance, and each sequence's name and
number of calls: every output is 33 bytes with the signature and an untouched guard, and
only a whole good frame changes the DTX pause state.

## Provenance

Each runner checks the hashes of the C sources, headers and upstream test files it uses,
verified byte-for-byte against upstream revision
`d2886bf3e648284ec798947b87f70022cf64d643`, builds the checkout's `src/core` and
`src/codec`, and links against those libraries.

## Checking

```bash
./reference/codec/run_amr_vector.sh | cmp - tests/vectors/codec/amr_vectors.ndjson
./reference/codec/run_sid_vector.sh | cmp - tests/vectors/codec/sid_vectors.ndjson
./reference/codec/run_ecu_vector.sh | cmp - tests/vectors/codec/ecu_vectors.ndjson
```
