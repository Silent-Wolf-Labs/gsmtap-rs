# GSM 05.03 channel coding reference

Ten harnesses call the public `libosmocoding`, `libosmocodec` and `libosmogsm` APIs
directly. Each writes NDJSON: a metadata line, followed by one record per descriptor or
call. Every destination byte starts as `0xa5`, and four guard bytes follow the requested
length. Soft bits stay within the documented `sbit_t` range of -127 to 127.

## xCCH

`xcch_vector.c` records:

- the `gsm0503_xcch` convolutional code and `gsm0503_fire_crc40` parity descriptors;
- `gsm0503_xcch_interleave()` and `gsm0503_xcch_deinterleave()` on inputs that reveal
  the whole permutation;
- `gsm0503_xcch_burst_map()`, with and without each stealing flag, and
  `gsm0503_xcch_burst_unmap()`;
- `gsm0503_xcch_encode()`, including every single-bit frame;
- `gsm0503_xcch_decode()` on upstream's frames, clean frames at several amplitudes,
  erased bursts, bit flips, additive noise, random erasures, altered stealing flags
  and input with no signal.

It replays the three xCCH frames in `tests/coding/coding_test.ok` and fails if the
bursts, frame, error count or bit total differ from that file.

`tests/vectors/gsm0503/xcch_vectors.ndjson` is read by
`tests/support/gsm0503_fixture.rs`, which pins an FNV-1a fingerprint of the file and
checks the sections, fields, provenance and buffer contract: encoded output is
unpacked bits with both stealing flags set, guard bytes stay untouched and a failed
decode leaves its destination alone.

## Convolutional codes and parity

`codes_vector.c` records, for each of the 45 `gsm0503_*` codes declared in
`osmocom/gsm/gsm0503.h`:

- the whole descriptor: rate, constraint length, frame length, termination, the
  output and state tables, the termination tables of the recursive codes and the
  puncture positions, plus `osmo_conv_get_input_length()` and
  `osmo_conv_get_output_length()`;
- `osmo_conv_encode()` on all-zero, all-one and alternating frames, the first and last
  single-bit frames and random frames;
- `osmo_conv_decode()` on clean frames at amplitudes 127 and 1, bit flips, additive
  noise, random erasures, an erased first quarter, all-zero input and random soft
  bits.

It also records the ten `gsm0503_parity` CRC descriptors, and for each one
`compute_bits`, `set_bits` and `check_bits` on random, all-zero and all-one inputs,
with the check repeated after flipping the first parity bit.

Upstream's `tests/conv/conv_gsm0503_test.ok` has no precomputed vectors. Its round
trips use random input seeded from the clock, so only the lengths it prints are
reproducible. The harness requires that file to name the same 45 codes in the same
order, with the same input and output lengths.

`osmo_conv_decode()` returns 0 from the correlation decoder, which takes every code
with N ≤ 4. `gsm0503_tch_f24` (N = 6) and `gsm0503_tch_afs_5_15` and
`gsm0503_tch_afs_4_75` (N = 5) go to the generic decoder, which returns its path
metric.

`tests/vectors/gsm0503/codes_vectors.ndjson` is read by
`tests/support/gsm0503_codes_fixture.rs`. It pins an FNV-1a fingerprint and upstream's
lengths, and checks the record order, fields, table shapes and buffer contract: outputs
are unpacked bits, guard bytes stay untouched, every parity check passes and every
flipped one fails.

## TCH/FS, TCH/EFS and FACCH/F

`tch_fr_vector.c` records:

- the `gsm610_bitorder` and `gsm660_bitorder` tables from `libosmocodec`, and
  `gsm0503_gsm_fr_map` and `gsm0503_gsm_efr_protected_bits`;
- `gsm0503_tch_fr_interleave()` and `gsm0503_tch_fr_deinterleave()` on inputs that
  reveal the whole permutation;
- `gsm0503_tch_burst_map()` for even and odd bursts, with no stealing flag and with
  each value, and `gsm0503_tch_burst_unmap()`;
- `gsm0503_tch_fr_encode()` on every single-bit FR frame in both bit orders and every
  single-bit EFR frame, random FR, EFR and FACCH frames, the zero-length bad-frame
  request and invalid lengths;
- `gsm0503_tch_fr_decode()` on FR (both bit orders), EFR, FACCH and bad-frame blocks:
  clean at several amplitudes, decoded with the other settings, erased bursts, bit
  flips, additive noise, random erasures, altered stealing flags, and input with no
  signal;
- `gsm0503_tch_fr_facch_encode()` and `gsm0503_tch_fr_facch_decode()`, including flag
  sums at and just above the FACCH decision threshold and speech blocks.

TCH/F interleaving spreads a block over eight bursts, using the even data bits of the
first four and the odd data bits of the last four. The encoders write only those
positions and the stealing flag of each burst, leaving the rest to the neighbouring
blocks. The harness starts every destination as `0xa5`, so the fixture shows the
untouched positions. When it decodes, it fills them with random soft bits.

The decoder takes a block as FACCH when the sum of `hu(B)` in the first four bursts
and `hl(B)` in the last four is negative. A speech block's bit errors cover only the
378 convolutionally coded bits, not the 78 unprotected class 2 bits. FR and EFR share
the 3-bit CRC, so an EFR block decoded as FR passes. The zero-length request encodes
all-zero bits with all-zero parity, which never decodes.

The harness replays the five `test_fr` frames (FR, EFR and three FACCH blocks) and
the three FACCH/F `test_facch` frames in `tests/coding/coding_test.ok`. It fails if the
bursts, frame, error count or bit total differ from that file. Like upstream, the
`test_facch` replay encodes into zeroed bursts.

`tests/vectors/gsm0503/tch_fr_vectors.ndjson` is read by
`tests/support/gsm0503_tch_fr_fixture.rs`. It pins an FNV-1a fingerprint and checks
the record order, fields, tables and buffer contract: an encoder writes exactly one
block's positions with bits or, on error, nothing, a decoder writes only the frame it
returns, and decode results agree with their bit totals and settings.

## TCH/HS and FACCH/H

`tch_hr_vector.c` records:

- the `gsm620_unvoiced_bitorder` and `gsm620_voiced_bitorder` tables from
  `libosmocodec`, and `gsm0503_tch_hr_interleaving` as data bit and burst pairs;
- `gsm0503_tch_hr_interleave()` and `gsm0503_tch_hr_deinterleave()` on inputs that
  reveal the whole permutation;
- `gsm0503_tch_hr_encode()` on every single-bit HR frame in an unvoiced (mode 0) and a
  voiced (mode 3) frame, random frames in each of the four modes, 15-byte RFC 5993
  frames with several ToC octets, random FACCH frames, the zero-length bad-frame request
  and invalid lengths, negative ones included;
- `gsm0503_tch_hr_decode2()` on the upstream, unvoiced, voiced, FACCH and bad-frame
  blocks: clean at several amplitudes and as an odd frame, erased bursts, bit flips,
  additive noise, random erasures, altered stealing flags in even and odd frames, flags
  outside the block, and input with no signal;
- `gsm0503_tch_hr_facch_encode()` and `gsm0503_tch_hr_facch_decode()`, including flag
  sums at and just above the FACCH decision threshold and speech blocks.

A speech block takes the even data bits of its first two bursts and the odd data bits
of the next two, with the `hu` flag of the first two and the `hl` flag of the others.
FACCH/H spreads 456 bits over six bursts and sets `hu` in the first four and `hl` in the
last four. Neighbouring blocks start two bursts apart. Every destination starts as
`0xa5`; when decoding, the harness fills the other positions with random soft bits and
the flags outside the block with speech values.

`gsm0503_tch_hr_decode2()` takes a block as FACCH only when `odd` is 0 and the sum of
those eight flags is negative. Its header documents `odd` as an odd or even frame
number, but 1 means that no FACCH/H can start with the block's first burst, which is
what osmo-bts passes (TS 45.002 clause 7 table 1). Then the flags are ignored. A speech block's bit errors cover only the 211
convolutionally coded bits, not the 17 class 2 bits. The two mode bits sit at channel
order positions 93 and 94 in both bit orders, so the decoder reads them first. A
15-byte frame is taken as an RFC 5993 ToC octet followed by the frame; the ToC isn't
checked. As for TCH/F, the zero-length request never decodes.

The harness replays the four `test_hr` frames (one HR and three FACCH blocks) and the
three FACCH/H `test_facch` frames in `tests/coding/coding_test.ok`, failing if the
bursts, frame, error count or bit total differ.

`tests/vectors/gsm0503/tch_hr_vectors.ndjson` is read by
`tests/support/gsm0503_tch_hr_fixture.rs`. It pins an FNV-1a fingerprint and checks
the record order, fields, tables and buffer contract: an encoder writes 232 positions
for speech, 464 for FACCH or, on error, nothing, a decoder writes only the frame it
returns, and decode results agree with their bit totals and odd flag.

## PDTCH CS-1 to CS-4

`pdtch_vector.c` records:

- the `gsm0503_pdtch_hl_hn_ubit` and `_sbit` stealing flag tables, the
  `gsm0503_usf2six`, `gsm0503_usf2twelve_ubit` and `_sbit` USF code tables, and the
  `gsm0503_puncture_cs2` and `_cs3` puncturing tables;
- `gsm0503_pdtch_encode()` on every single-bit block of each coding scheme, spare bits
  included, each USF in each scheme, random blocks and invalid lengths;
- `gsm0503_pdtch_decode()` on the upstream and random blocks of each scheme: clean at
  several amplitudes, erased bursts, bit flips, additive noise, random erasures, the
  stealing flags of each scheme, flags with no information and one flag wrong; each
  USF in each scheme; and input with no signal.

The encoder writes all 464 burst positions, flags included, or nothing for a length
other than 23, 34, 40 or 54. The decoder picks the scheme whose `hl` and `hn` flags are
nearest, the first on a tie, so blocks with no flag information decode as CS-1. It sets
the USF even when the parity check fails. On CS-1 the USF comes back with its three bits
reversed, unlike CS-2 to CS-4. CS-2, CS-3 and CS-4 leave the spare bits of the last
octet as they were in the destination, which shows as `0xa5` bits. CS-4 reports 0 or
444 bit errors of 444. Every decode passes a USF pointer.

The harness replays the eight GPRS `test_pdtch` blocks in `tests/coding/coding_test.ok`,
failing if the bursts upstream prints (the first three), the block, the error count or
the bit total differ.

`tests/vectors/gsm0503/pdtch_vectors.ndjson` is read by
`tests/support/gsm0503_pdtch_fixture.rs`. It pins an FNV-1a fingerprint and checks the
record order, fields, the tables against each other (soft tables against bit tables,
USF codes starting with the USF, 456 unpunctured bits) and the buffer contract.

## TCH/AFS and AMR DTX

`tch_afs_vector.c` records:

- the `gsm0503_afs_ic_ubit` and `_sbit` in-band tables and every
  `gsm0503_amr_dtx_frame_name()`;
- `gsm0503_tch_afs_encode()` on every single-bit frame of each mode, with the in-band id
  cycling, random frames, bad frames (length 0), FACCH/F (which C encodes without
  checking `ft` and `cmr`), a mixed codec set, and the calls C rejects: invalid lengths,
  `ft` outside the codec set, `cmr` or `ft` above 3 and a codec number above 7;
- `gsm0503_tch_afs_decode()` and `gsm0503_tch_afs_decode_dtx()` on frames of each mode,
  in both the CMI and the CMR phase, bad frames, FACCH, codec sets of one to four modes,
  in-band ids beyond the set, speech after DTX blocks, input with no signal, all
  negative and random soft bits;
- `gsm0503_detect_afs_dtx_frame2()` on SID_FIRST, SID_UPDATE and ONSET blocks with each
  in-band id, with bit errors and erasures, and on speech and random soft bits;
- `gsm0503_tch_afs_decode_dtx()` on SID_FIRST, both windows of SID_UPDATE (with good and
  damaged comfort noise) and ONSET blocks with each in-band id, in both phases.

C has no SID or ONSET encoder, so the harness builds those blocks as TS 45.003 3.9
specifies, from C's own in-band tables, CRC14, SID_UPDATE convolutional code and
interleavers. Before each decode of such a block it writes a `dtx_source` record with
the frame type, the in-band ids it built in and the comfort noise bits, so a consumer can
take expected values from the inputs where C doesn't read them. Detect records carry the
built id in `in_band`. `cmr` starts as 0xee, except in the upstream SID_UPDATE replay,
which starts it at 0 as upstream does, and `mode_id` starts as 99.

C reads no in-band data from SID frames, writes an ONSET's CMI to `cmr` in the CMR phase,
and writes an ONSET's id to `ft` even when it is beyond the codec set
(`onset_small_acs`). An in-band id beyond the set returns the id with no frame. Speech
decodes write 0 to the spare bits of the last octet.

The harness replays the TCH/AFS parts of upstream's `tests/dtx/dtx_gsm0503_test.c`,
parsing its soft bit strings from the test source, and fails if the detected frame
types, counts or decoded bytes differ from `tests/dtx/dtx_gsm0503_test.ok`.

`tests/vectors/gsm0503/tch_afs_vectors.ndjson` is read by
`tests/support/gsm0503_tch_afs_fixture.rs`. It pins an FNV-1a fingerprint and checks the
record order, fields, the tables against each other, the encoder's written positions
and flags, decode return values against their bit totals, the in-band rules, untouched
guard bytes, detection counts against the threshold, and the DTX sources.

## TCH/AHS and its DTX

`tch_ahs_vector.c` records:

- the `gsm0503_ahs_ic_ubit` and `_sbit` in-band tables;
- `gsm0503_tch_ahs_encode()` on every single-bit frame of each mode, with each in-band
  id, on random frames, bad frames and FACCH/H, with codec sets of one to four modes, and
  on the 10.2 and 12.2 kbit/s modes, which C rejects;
- `gsm0503_tch_ahs_decode()` and `gsm0503_tch_ahs_decode_dtx()` on frames of each mode in
  both phases, at several amplitudes, with bit flips, erasures, noise, erased bursts,
  in-band ids beyond the set, and with each `odd` on FACCH/H and on speech blocks with
  stealing flags set. Where an `odd` = 0 decode's stealing flags give one decision summed
  over the seven flags C reads and the other over all eight, the harness first records
  the same bursts with `odd` = 1, so C's speech decode of them is in the fixture too;
- `gsm0503_detect_ahs_dtx_frame2()` on each DTX block's 228 bits followed by 228 zeros,
  with each in-band id, and on speech blocks;
- `gsm0503_tch_ahs_decode_dtx()` on SID_UPDATE, SID_FIRST_P1 and P2, SID_FIRST_INH,
  SID_UPDATE_INH and ONSET, built in a stream of bursts as TS 45.003 3.10 specifies,
  with each in-band id in both phases, damaged comfort noise and codec sets too small
  for the id.

As for TCH/AFS, the harness builds the DTX blocks from C's own tables, CRC14, SID_UPDATE
code and interleavers, and writes a `dtx_source` record with the frame, the ids and the
comfort noise before each decode. `cmr` and the bytes after the codec set start as 0xee.

C's INH checks read 114 bits past the 228-bit block, which `gsm0503_tch_ahs_decode_dtx()`
leaves uninitialized on its stack. The harness clears 16 KiB of stack before each
decode, so those bits read as 0 and the output is reproducible. To see that C's result
depends on them, run:

```bash
./reference/gsm0503/run_tch_ahs_vector.sh --uninitialized
```

It decodes the first 228 bits of upstream's SID_FIRST_INH sample, after filling the
stack with each phase of a pattern carrying the marker and once after clearing it. One
phase gives AHS_SID_FIRST_INH with no bit errors, the others and the cleared stack give
speech with 32 of 212 wrong, so the result depends on memory C never wrote. The fixture
doesn't contain this output.

C decides FACCH/H from seven stealing flags, misses INH blocks built as the spec
specifies, reads no in-band data from SID_UPDATE, SID_FIRST_P1 or INH frames, writes an
ONSET's CMI to `cmr` in the CMR phase, writes ONSET and SID_FIRST_P2 ids to `ft`
unchecked, and for a SID_FIRST_P2 in the CMI phase reads `codec[id]` past the set
(`sid_first_p2_small_acs`). For a 10.2 or 12.2 kbit/s mode it returns -1 with 159 of
159 bits wrong. Without DTX, an in-band id beyond the set leaves the counts alone.

The harness replays the TCH/AHS parts of upstream's `tests/dtx/dtx_gsm0503_test.c`, and
fails if the detected frame types, counts or decoded bytes differ from
`tests/dtx/dtx_gsm0503_test.ok`.

`tests/vectors/gsm0503/tch_ahs_vectors.ndjson` is read by
`tests/support/gsm0503_tch_ahs_fixture.rs`. It pins an FNV-1a fingerprint and checks the
record order, fields, the tables, the encoder's written positions for speech and
FACCH/H, decode return values against their bit totals, the in-band rules, untouched
guard bytes, detection counts against the threshold, the zeros after each detected
block, and the DTX sources.

## CSD data channels

`csd_vector.c` records:

- `gsm0503_tch_f96_interleave()` and `_deinterleave()` on each position's low and high
  byte and on random bytes, into destinations that start as `FILL`;
- every TCH/F14.4, F9.6, F4.8, H4.8, F2.4 and H2.4 encoder on each single data bit,
  into cleared bursts, as the list of positions that became 1;
- each encoder on random data into bursts holding zeros, `FILL`, ones, set `hu` or `hl`
  stealing flags, a mix of flags, or random bits, with the bursts before and after;
- streams of eleven random blocks, block n encoded at burst 4n into cleared bursts, with
  no FACCH or with a FACCH/F (FACCH/H on the half-rate channels) at block 5, encoded
  before or after that data block;
- each decoder on the window of block 5 of a stream at several amplitudes, with erased
  bursts, bit flips, noise, erasures and set stealing flags, on the windows of blocks 3
  to 6 of the FACCH streams, and on all-zero, all-one and random soft bits, with
  `gsm0503_tch_fr_facch_decode()` or `_hr_` on the FACCH.

Data is unpacked bits, one byte per bit. Every encoder but TCH/F2.4 ORs its block into
the bursts it is given and skips each half burst whose stealing flag there is set; it
writes no flags. TCH/F2.4 maps like TCH/FS, writing half of each burst and clearing its
flag. The decoders don't read the flags and always return the block's bit count, with
456 bits compared.

The harness replays upstream's `test_csd`, with and without FACCH, and fails if a
decoded block or count, or the FACCH block and its counts, differ from
`tests/coding/coding_test.ok`.

`tests/vectors/gsm0503/csd_vectors.ndjson` is read by
`tests/support/gsm0503_csd_fixture.rs`. It pins an FNV-1a fingerprint and checks the
record order, fields, that every data bit of every channel is recorded in order, that
encoders write only data positions (the 22-burst ones only setting bits, TCH/F2.4 also
clearing flags), decode results against the channel's bit count and guard bytes, and
the FACCH results.

## EGPRS PDTCH MCS-1 to MCS-9

`egprs_vector.c` records:

- `gsm0503_pdtch_egprs_encode()` for every CPS value of each header type at every
  downlink length of that type, each USF of each MCS, every header bit but the CPS field
  and sampled data and spare bits of MCS-1, 5 and 7, and 17 lengths that aren't an MCS;
- `gsm0503_pdtch_egprs_decode()` on uplink blocks of every CPS value; on blocks of each
  MCS at several amplitudes, with erased bursts, bit flips, noise, erasures, a lost
  header, lost data, a lost first or second half for MCS-7 to MCS-9, inverted stealing
  bits and other puncturings; on downlink bursts, which fail the uplink header check;
  on lengths other than 464 and 1392; and on all-zero, all-one and random soft bits.

C encodes only the downlink and decodes only the uplink, so the harness codes uplink
blocks itself, from C's exported CRCs, convolutional codes, puncturing tables, uplink
interleavers and burst maps, and `gsm0503_mcs5_burst_swap()`. For MCS-1 P1 it uses a
copy of C's puncturing table corrected as TS 45.003 5.1.5.1.4 gives it, sending coded
bit 73 and not 71 (osmocore-rs LB-048). C decodes such a clean block with two bit
errors.

An encode returns 464 or 1392 bits, or -1 for a length or CPS value it refuses, leaving
the bursts alone. A decode returns the uplink block's bytes, -EIO when the header's
parity check fails or for MCS-7 to MCS-9 CPS values 29 to 31, -EINVAL for MCS-7 CPS
values 3 and 7, -ENOTSUP for MCS-1 to MCS-4 CPS value 15, -EFAULT when a data block's
parity check fails, or -EOVERFLOW for a length other than 464 and 1392. `n_bits_total`
counts the data block's mother code, punctured bits included (osmocore-rs LB-049).
The decoder leaves the spare bits of the block's last byte as they were.

The harness replays the EGPRS block of upstream's `test_pdtch` and fails if its bursts
differ from `tests/coding/coding_test.ok`; it records the encode and the uplink decode
of those bursts, which fails the header check as upstream's does.

`tests/vectors/gsm0503/egprs_vectors.ndjson` is read by
`tests/support/gsm0503_egprs_fixture.rs`. It pins an FNV-1a fingerprint and checks the
record order, fields, encode results against the block length, refused encodes that
leave the bursts alone, unpacked burst bits, decode results against the MCS's uplink
length and mother code counts, and guard bytes.

## RACH and SCH

`rach_sch_vector.c` records:

- `gsm0503_rach_ext_encode()` for every 8-bit and 11-bit RA with BSICs 0x3f, 0x00 and
  0x1a, as upstream's `test_rach` and `test_rach_ext` do, and for every BSIC;
- `gsm0503_rach_decode_ber()` and `gsm0503_rach_ext_decode_ber()` on those bursts with
  upstream's erasures, on the six 11-bit bursts in `tests/coding/coding_test.c`, and on
  clean bursts at several amplitudes, bit flips, random erasures, additive noise, each
  wrong BSIC bit, the other format and input with no signal;
- `gsm0503_sch_encode()` on upstream's `test_sch` blocks, every bit of the four input
  bytes and random blocks, and `gsm0503_sch_decode()` with the same kinds of damage.

C takes the low 8 or 11 bits of the RA and the low six bits of the BSIC, so RA 256 and
BSIC 64 encode like 0, and every encode returns 0. The fixture records those calls as
`ra_out_of_range` and `bsic_out_of_range`. A RACH decode leaves the RA alone when the
parity check fails, and always sets the counts; the 11-bit code is punctured, so both
formats count 36 bits. The SCH decoder writes only bit 0 of the last byte, leaving its
other seven bits as they were, and the encoder ignores them. With BSIC 0x3f an all-zero
burst passes the RACH parity check as RA 0.

The harness reads the 11-bit bursts from `coding_test.c`, and fails if their decoded RAs,
the RACH round trips, or the SCH bursts and decoded blocks differ from
`tests/coding/coding_test.ok`. Like upstream, the `test_sch` replay clears the last
byte's high bits before comparing.

`tests/vectors/gsm0503/rach_sch_vectors.ndjson` is read by
`tests/support/gsm0503_rach_sch_fixture.rs`. It pins an FNV-1a fingerprint and checks
the record order, fields and buffer contract: bursts are unpacked bits with untouched
guard bytes, each upstream round trip decodes the RA it encoded, a failed RACH decode
leaves the RA alone, and an SCH decode writes only its information bits.

## Provenance

Each runner checks the hashes of the sources and headers it uses. The xCCH runner also
checks `tests/coding/coding_test.c` and `tests/coding/coding_test.ok`. The codes runner
also checks `tests/conv/conv_gsm0503_test.c`, `tests/conv/conv.c`, `tests/conv/conv.h`
and `tests/conv/conv_gsm0503_test.ok`. The TCH/FR runner also checks `gsm0503_tables.c`
and its header, `src/codec/gsm610.c`, `src/codec/gsm660.c`,
`include/osmocom/codec/codec.h` and both `coding_test` files. The TCH/HR runner checks
the same files with `src/codec/gsm620.c` in place of `gsm610.c` and `gsm660.c`. The PDTCH
runner checks the TCH/HR runner's files without the codec ones, plus the `crc16gen`
source and header. The TCH/AFS runner checks the PDTCH runner's files with
`gsm0503_amr_dtx.c` and its header, `src/core/utils.c`, `include/osmocom/core/utils.h`
and `tests/dtx/dtx_gsm0503_test.c` and `.ok` in place of the `coding_test` files. The TCH/AHS
runner checks the same files as the TCH/AFS runner. The CSD runner checks the TCH/HR runner's
files without the codec ones, plus `src/core/bits.c`, `src/core/utils.c` and their headers. The EGPRS
runner checks the CSD runner's files with the `crc16gen` source and header in place of
`crc64gen`'s, plus `include/osmocom/core/crcgen.h`, `src/gsm/gprs_rlc.c` and
`include/osmocom/gsm/protocol/gsm_44_060.h`. The RACH and SCH runner also
checks `src/core/bits.c`, `include/osmocom/core/bits.h`, the `crc16gen` source and header
and both `coding_test` files.

All are verified byte-for-byte against upstream revision
`d2886bf3e648284ec798947b87f70022cf64d643`, except the files the build generates, which
upstream doesn't track: `src/gsm/gsm0503_conv.c`, `include/osmocom/gsm/gsm0503.h` and
the `crc8gen`, `crc16gen` and `crc64gen` sources and headers. For those, the generators
`utils/conv_gen.py`, `utils/conv_codes_gsm.py`, `src/core/crcXXgen.c.tpl` and
`include/osmocom/core/crcXXgen.h.tpl` are verified instead.

## Decoder backends

C selects a scalar, SSE or AVX correlation decoder by CPU at run time. To check that
the fixtures don't depend on that, run:

```bash
./reference/gsm0503/run_xcch_vector.sh --check-backends
./reference/gsm0503/run_codes_vector.sh --check-backends
./reference/gsm0503/run_tch_fr_vector.sh --check-backends
./reference/gsm0503/run_tch_hr_vector.sh --check-backends
./reference/gsm0503/run_pdtch_vector.sh --check-backends
./reference/gsm0503/run_tch_afs_vector.sh --check-backends
./reference/gsm0503/run_tch_ahs_vector.sh --check-backends
./reference/gsm0503/run_csd_vector.sh --check-backends
./reference/gsm0503/run_egprs_vector.sh --check-backends
./reference/gsm0503/run_rach_sch_vector.sh --check-backends
```

Each builds its harness once per backend from the pinned sources, confirms that the
forced decoder replaces the library's, and compares the complete output with the linked
library's. All three backends are identical for every fixture. It needs an x86-64 CPU with AVX2.

## Checking

```bash
./reference/gsm0503/run_xcch_vector.sh | cmp - tests/vectors/gsm0503/xcch_vectors.ndjson
./reference/gsm0503/run_codes_vector.sh | cmp - tests/vectors/gsm0503/codes_vectors.ndjson
./reference/gsm0503/run_tch_fr_vector.sh | cmp - tests/vectors/gsm0503/tch_fr_vectors.ndjson
./reference/gsm0503/run_tch_hr_vector.sh | cmp - tests/vectors/gsm0503/tch_hr_vectors.ndjson
./reference/gsm0503/run_pdtch_vector.sh | cmp - tests/vectors/gsm0503/pdtch_vectors.ndjson
./reference/gsm0503/run_tch_afs_vector.sh | cmp - tests/vectors/gsm0503/tch_afs_vectors.ndjson
./reference/gsm0503/run_tch_ahs_vector.sh | cmp - tests/vectors/gsm0503/tch_ahs_vectors.ndjson
./reference/gsm0503/run_csd_vector.sh | cmp - tests/vectors/gsm0503/csd_vectors.ndjson
./reference/gsm0503/run_egprs_vector.sh | cmp - tests/vectors/gsm0503/egprs_vectors.ndjson
./reference/gsm0503/run_rach_sch_vector.sh | cmp - tests/vectors/gsm0503/rach_sch_vectors.ndjson
```
