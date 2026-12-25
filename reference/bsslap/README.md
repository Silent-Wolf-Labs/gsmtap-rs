# BSSLAP reference harness

`bsslap_vector.c` calls libosmogsm's BSSLAP functions (3GPP TS 48.071) directly and writes
NDJSON. Run it with:

```bash
./reference/bsslap/run_bsslap_vector.sh > tests/vectors/bsslap/bsslap_vectors.ndjson
```

Values are strings, numbers in decimal and octets in hex, with `-` where there is none. The
sections are:

- `name` for `osmo_bsslap_msgt_name()` of every octet;
- `encode` for `osmo_bsslap_enc()`: every message type, every cause, timing advance and octet of
  a Channel Description, and cell identities of 0 to 16 set bits. `out` is what it appended;
- `decode` for `osmo_bsslap_dec()`: each message cut at every octet, with every combination of
  the mandatory elements, and with every optional element that TS 48.071 4.2 has in it; all
  message types; every order of a Reset's elements, and repeated ones; every element
  identifier alone, and with its element as clause 5 has it, before and after the mandatory
  ones; the elements whose format in C differs, with every first octet, and RRLP elements of up
  to 512 octets; and every value of the mandatory elements.

A decode starts with a struct of `0x55` and records what C wrote also when it fails, and C's
`struct osmo_bsslap_err`. The harness repeats each without an error pointer and fails unless the
result is the same.

There is no record of `osmo_bsslap_iei_names`, which libosmogsm doesn't export.

## Recorded C behavior

- **Location Area Code, TFI, Power-Up Starting Time:** are read with a length octet that they
  don't have (5.19, 5.31, 5.32), so a Reset with one gives -22 for all but one of the 256
  values recorded of each.
- **RRLP:** is read with one octet of length, not two (5.16). Of the lengths recorded, only 1
  gives 0.
- **Missing elements:** give -22 with the cause 3, "data missing", but 0 if the message has no
  element at all.
- **Unknown elements:** give -22. Of repeated elements the first counts.
- **Causes:** any octet is taken.
- **After an error:** the message type and the elements before the missing one are written.
- **Other message types:** encoding returns -95 and leaves the type's octet in the message.
- **TA Request:** octets after the message type are ignored.

## Provenance

The runner checks the hashes of the sources, headers and upstream test it lists. Each was
verified byte-for-byte against upstream revision
`d2886bf3e648284ec798947b87f70022cf64d643`. It also builds upstream's `bsslap_test.c` with the
same library, and fails unless its output matches `bsslap_test.ok`.

## Fixture

`tests/vectors/bsslap/bsslap_vectors.ndjson` starts with a metadata line.
`tests/support/bsslap_fixture.rs` pins an FNV-1a fingerprint of the file and checks the
sections, fields, provenance and result codes.
