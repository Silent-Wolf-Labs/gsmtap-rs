# BSSMAP-LE reference harness

`bssmap_le_vector.c` calls libosmogsm's BSSMAP-LE functions (3GPP TS 49.031) directly and writes
NDJSON. Run it with:

```bash
./reference/bssmap_le/run_bssmap_le_vector.sh > tests/vectors/bssmap_le/bssmap_le_vectors.ndjson
```

Values are strings, numbers in decimal and octets in hex, with `-` where there is none. The
sections are:

- `name` for `osmo_bssmap_le_msgt_name()` of every octet;
- `msgt` for `osmo_bssmap_le_msgt()`: every message type with two discriminators, and messages of
  0 to 3 octets;
- `encode` for `osmo_bssap_le_enc()`: a request with every combination of its optional elements,
  every location type and kind of cell, each octet of the client type, priority and quality of
  service, identities of every type and length; every cause and first octet of an area; every
  type of BSSLAP message, message type and discriminator. `out` is the message, and `text` what
  `osmo_bssap_le_pdu_to_str_buf()` and `osmo_bssap_le_pdu_to_str_c()` say of it;
- `decode` for `osmo_bssap_le_dec()`: each message cut at every octet, and with every single
  element alone and left out; every combination of a request's elements; all message types; every
  element identifier alone, and with its element as clause 10 has it; every octet of the elements
  without a length; and the values of each element that C reads, with too few and too many
  octets.

`pdu` has the fields of the message that are present, with spaces between them:

| Field | Parts |
| --- | --- |
| `cause` | The cause of a Reset |
| `location` | Location information, positioning method |
| `cell` | Discriminator, MCC, MNC, 1 for a 3-digit MNC, LAC, CI, SAC |
| `client`, `priority` | The octet |
| `qos` | The 4 octets |
| `apdu` | BSSLAP message type, cell identity, timing advance, Channel Description, cause |
| `imsi`, `imei` | Type of identity, digits or TMSI |
| `estimate` | The octets of the area without the zeros at the end |
| `lcs` | 1 if present, cause, diagnostic |

A decode starts with a struct of `0x55` and records what C wrote also when it fails, and the
text of its error. The harness fails if an error has the `bssmap_le_err` that C never sets.

There is no record of `osmo_bssmap_le_iei_names`, which libosmogsm doesn't export. The Location
Type and LCS Cause functions have theirs in [`gsm0808/`](../gsm0808/README.md).

## Recorded C behavior

- **Errors:** always -22, with the message type and the elements before the wrong one written.
- **Reset:** a cause that `gsm0808_get_cause()` can't read gives 0, with -22 or -74 as the cause.
- **IMSI, IMEI:** give -22 if the type of identity inside is another one.
- **Multilateration elements:** ten that have no length octet (10.34, 10.36 to 10.39, 10.41 to
  10.45) are read with one, so nearly every message that has one gives -22.
- **APDU:** the spare bit of the protocol ID gives -22, as do all protocols but BSSLAP.
- **Additional octets:** give -22 in the Location Type, LCS Priority, LCS QoS, LCS Cause and
  Geographic Location. A Cell Identifier may have them.
- **Reserved LCS client types:** give -22, but are sent.
- **Encoding:** returns a null pointer for another discriminator, a message type or BSSLAP
  message it doesn't have, and digits of a wrong number. Identities of another type than their
  field's are left out, and an abort has a cause also if it isn't `present`.
- **High accuracy point with uncertainty ellipse:** is sent with three octets too many.

## Provenance

The runner checks the hashes of the sources, headers and upstream test it lists. Each was
verified byte-for-byte against upstream revision
`d2886bf3e648284ec798947b87f70022cf64d643`. It also builds upstream's `bssmap_le_test.c` with the
same library, and fails unless its output matches `bssmap_le_test.ok`.

## Fixture

`tests/vectors/bssmap_le/bssmap_le_vectors.ndjson` starts with a metadata line.
`tests/support/bssmap_le_fixture.rs` pins an FNV-1a fingerprint of the file and checks the
sections, fields, provenance and result codes.
