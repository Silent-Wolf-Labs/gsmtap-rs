# BSSMAP reference

These harnesses call libosmogsm's BSSMAP functions (GSM 08.08, now 3GPP TS 48.008) directly.

## Protocol

`protocol_vector.c` covers the parts of `gsm0808.h`, `gsm0808_utils.h` and
`protocol/gsm_08_08.h` that don't belong to one message, and the Global Call Reference of
`gsm29205.h`. It writes one section per kind of record:

- `definition` for every tag's type and fixed length in `gsm0808_att_tlvdef()` and
  `gsm0808_old_bss_to_new_bss_info_att_tlvdef`;
- `name` for every octet in eleven name tables, and `location` for
  `gsm0808_diagnostics_octet_location_str()` and `gsm0808_diagnostics_bit_location_str()`.
  Text is in hex;
- `cause_class` for `gsm0808_cause_class()` and `gsm0808_cause_ext()` of every octet;
- `cause_encode` for `gsm0808_enc_cause()` on every one-octet cause, and every first octet
  with eight second octets;
- `cause_get` for `gsm0808_get_cause()` without a cause, with an empty one, and with every
  first octet in values of 1 to 3 octets;
- `parse` for `tlv_parse()` with either table: every tag alone and followed by 24 octets,
  messages laid out as TS 48.008 3.2.1 has them (source `spec`), and messages from C's own
  builders (source `builder`);
- `gcr_encode`, `gcr_decode` and `gcr_equal` for the Global Call Reference: network ID
  lengths of 0 to 8 and 255, every input length up to 2 past the end, every value of each
  length byte, and references that differ in one octet.

A decode starts with a struct of `0x55`, so a record shows which fields C wrote.

### Recorded C behavior

- **Flags with a value:** the table defines Connection Release Requested (0x36),
  LCLS-Correlation-Not-Needed (0x8c) and LCLS-Break-Request (0x8e) as TV, though each is
  one octet (TS 48.008 3.2.2.3, 3.2.2.118, 3.2.2.120). The parser returns -2 for C's own
  LCLS-NOTIFICATION with a break request and its ASSIGNMENT REQUEST without correlation.
- **Wrong lengths:** Resource Available (0x03) has 21 octets after its tag and Trace
  Reference (0x27) one, not 20 and 2 (3.2.2.4, 3.2.2.39).
- **Unknown field elements:** parsing stops at one with -3, though 3.1.19.7 asks to skip it.
- **Causes:** a one-octet cause with octets after it gives `-EINVAL`, and a two-octet cause
  cut off after the first gives that octet. A whole two-octet cause gives only its second
  octet, as upstream's tests expect. A missing or empty cause gives `-EBADMSG`.
- **Encoding causes:** the high octet is written only when it's of the form `1xxx0000`, and
  dropped otherwise.
- **Names:** other values give `unknown 0x..`. Message 0x45 is `CIRC GORUP BLOCK ACK`.
- **Global Call Reference:** `osmo_enc_gcr()` writes nothing and returns 0 for a network ID
  that isn't 3 to 5 octets long. `osmo_dec_gcr()` returns `-EBADMSG` for a short input,
  `-EINVAL` for the network ID's length, and `-ENOENT` for the call reference ID's. It
  ignores the node ID's length, and octets after the reference.

### Provenance

The runner checks the hashes of the sources, headers and upstream tests it lists. Each was
verified byte-for-byte against upstream revision
`d2886bf3e648284ec798947b87f70022cf64d643`.

The harness replays upstream's `gsm29205_test` and the `test_dec_confusion` part of
`gsm0808_test` with the same calls, and records them, and `test_gsm0808_enc_cause`'s two
causes, with the source `upstream`. It fails unless the output it prints matches
`gsm29205_test.ok` and that part of `gsm0808_test.ok` byte for byte.

## Fixtures

`tests/vectors/gsm0808/protocol_vectors.ndjson` starts with a metadata line, followed by one
section per kind of record. `tests/support/gsm0808_protocol_fixture.rs` pins an FNV-1a
fingerprint of the file and checks the sections, fields, provenance, result codes and that
failed decodes left their outputs alone.

## Checking

```bash
./reference/gsm0808/run_protocol_vector.sh | cmp - tests/vectors/gsm0808/protocol_vectors.ndjson
```
