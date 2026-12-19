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

## Cell identifiers

`cell_id_vector.c` covers the Cell Identifier, its list and its list segments
(TS 48.008 3.2.2.17, 3.2.2.27 and 3.2.2.27a to f). A cell is its values in decimal with dots
between them, MCC, MNC and the three-digit flag first, or `-` for a kind without values. The
sections are:

- `discr_name`, `cell_name` and `list_name` for the names, the last also with every buffer
  size up to one that's large enough;
- `item_decode` and `item_encode` for `gsm0808_decode_cell_id_u()` and
  `gsm0808_msgb_put_cell_id_u()`;
- `list_encode` and `list_decode` for `gsm0808_enc_cell_id_list2()` and
  `gsm0808_dec_cell_id_list2()`: every first octet, every kind at each length up to 23 and
  from 253 to 255, and lists at and past what a length octet can count;
- `list_add` and `to_list` for every two kinds, cells that differ in one value, and a full
  list;
- `cell_encode` and `cell_decode` for `gsm0808_enc_cell_id()` and `gsm0808_dec_cell_id()`;
- `segment_encode` and `segment_decode` for the five segment elements, C's own encodings
  (source `encoder`) and segments laid out as 3.2.2.27a has them (source `spec`);
- `match` and `list_match` for every two sample cells, and every index in a list;
- `to_cgi` and `from_cgi`.

`OSMO_ASSERT()` aborts where C is asked to encode a UTRAN kind or an unknown one, so there is
no record of that.

### Recorded C behavior

- **Long lists:** the length octet wraps past 255, after 36 CGIs, 63 LAC-CIs or 50 LAIs. The
  `uint8_t` result wraps from 256 on, so 127 LACs, which fit, return 1.
- **Segments:** the encoder puts a whole Cell Identifier List element, with its identifier
  and length, after the sequence octet. The decoder expects only the value, so it returns
  `-EINVAL` for every segment C encodes. It also writes the sequence octet in elements 0x71
  to 0x74, which don't have one (3.2.2.27b to f).
- **Segment layouts:** LAC-CI and CI segments start with a PLMN or a LAI that all their
  cells share. C reads it as cells and never writes it. Kind 7, a list of PLMNs, gives
  `-EINVAL`.
- **Matching:** two SAIs that differ only in the SAC match, also exactly, and so do two
  CGI-PSs that differ only in the RAC. `gsm0808_cell_id_list_add()` drops such a CGI-PS as
  a duplicate. NO-CELL matches NO-CELL and BSS matches BSS, though both are documented as
  never matching.
- **Extra octets:** `gsm0808_dec_cell_id()` returns `-EINVAL` when the octets after the cell
  could be another one, and ignores fewer.
- **Empty lists:** a list without a whole cell decodes to no cells, except for LAC-CI, which
  gives `-EINVAL`.
- **From a CGI:** a SAI gets SAC 0 and a CGI-PS RAC 0.
- **CGI-PS:** elements hold the CGI without the RAC.

## Channel elements

`channel_vector.c` covers the elements of TS 48.008 that describe a channel. A codec is its
FI, PI, PT and TF flags, type and configuration in decimal with dots between them. The
sections are:

- `rate_code` for the data rate constants of the Channel Type;
- `addr_encode` and `addr_decode` for `gsm0808_enc_aoip_trasp_addr()`, also with too little
  room, and `gsm0808_dec_aoip_trasp_addr()`;
- `osmux_decode`, `kc128_encode`, `kc128_decode` and `call_id_decode`;
- `codec_encode`, `codec_decode`, `codec_list_encode` and `codec_list_decode` for
  `gsm0808_enc_speech_codec2()`, `gsm0808_dec_speech_codec()` and their list variants, up to
  and past 255 octets;
- `channel_encode`, `channel_decode` and `channel_name` for `gsm0808_enc_channel_type()`,
  `gsm0808_dec_channel_type()` and `gsm0808_channel_type_name()`;
- `speech_map` for `gsm0808_chan_type_to_speech_codec()` and
  `gsm0808_speech_codec_from_chan_type()` of every octet;
- `amr_modes` and `amr_mode_name` for the AMR tables;
- `amr_to_cfg` for `gsm0808_sc_cfg_from_gsm48_mr_cfg()` on every set of modes at both rates,
  and `amr_from_cfg` for `gsm48_mr_cfg_from_gsm0808_sc_cfg()` on every low octet and every
  high octet. The harness fails unless all 65,536 configurations give what their low octet
  gives;
- `encrypt_encode` and `encrypt_decode` for `gsm0808_enc_encrypt_info()` and
  `gsm0808_dec_encrypt_info()`;
- `lcls_encode` and `lcls_decode` for `gsm0808_enc_lcls()` and `gsm0808_dec_lcls()`, and
  `lcls_dump` and `gcr_dump` for the variants of `osmo_lcls_dump()` and `osmo_gcr_dump()`.
  Each dump starts with another text in C's static buffer.

Messages and structs hold `0x55` before each call, so a record shows what C wrote, also where
it failed. There is no record of calls for which `OSMO_ASSERT()` aborts: an address that
isn't IPv4 or IPv6, an unknown channel indicator, over 9 speech versions, a transparent
service with allowed rates, and algorithms that aren't 1 to 8.

### Recorded C behavior

- **Data rates:** `GSM0808_DATA_RATE_NON_TRANSP_14k5` is 0x14. TS 48.008 3.2.2.11 has 0x18.
- **Channel Type:** the asymmetry preference is read from bits 2 and 1, not 7 and 6. Nine
  speech versions that all say another follows give a count of 10. Over 11 octets give
  `-EINVAL`. The third octet of a signalling channel isn't counted.
- **Codecs:** on an error the encoders leave a part of the element in the message. Empty
  lists are encoded and decoded.
- **AMR:** modes give every one of S8 to S10, S12 and S14 that has one of them, not only
  those that have no others. In the other direction S8 to S15 are ignored, so any of them
  alone gives `-EINVAL`. S1 includes 12.2 kbit/s, which half rate doesn't have.
- **Encryption:** an element without algorithms, or with a key of any length, is encoded. The
  decoder refuses it.
- **LCLS:** spare bits count as part of the configuration and control. A Global Call
  Reference that can't be encoded leaves its tag and an unset length in the message.
- **Dumps:** `osmo_lcls_dump_buf()`, `osmo_lcls_dump_c()` and `osmo_gcr_dump_buf()` return the
  static buffer with its old text, not their own. `osmo_gcr_dump()` returns the old text if
  there is no reference.

## Connection messages

`message_vector.c` covers the builders of the messages about a connection, and of DTAP. Each
section is for one builder, except where the simpler variant of a builder must give the same
octets: the harness then calls both and fails if they differ. A record has the arguments,
`-` for a null pointer, the offsets of the L3 and L4 headers, and the message, or `-` for a
null pointer. An argument that is a struct is the value of the element that C's own encoder
makes of it, or `!` for one that can't be encoded: a codec of unknown type, or LCLS with a
network ID that's too short. The sections are:

- `complete_layer3`, with layer 3 messages of up to 300 octets;
- `reset`, `reset_ack`, `clear_complete` and `classmark_request`, which have no arguments;
- `clear_request`, `clear_command_old` for `gsm0808_create_clear_command()`, `clear_command`
  for `gsm0808_create_clear_command2()`, and `cipher_reject`, each with every octet as a
  cause, `cipher_reject_ext`, and `sapi_reject` with every link;
- `cipher_command` and `cipher_complete`, the latter with every algorithm and with layer 3
  messages of up to 260 octets;
- `classmark_update` with lengths of 0 and up;
- `lcls_control`, `lcls_control_ack` and `lcls_notification`, also with unknown values;
- `assignment_request` with every set of optional elements for speech, data and signalling,
  `assignment_complete` with every set, and `assignment_failure` with every cause;
- `paging` and `common_id`, also with IMSIs that aren't valid, and `paging_old` for the
  deprecated `gsm0808_create_paging()`;
- `dtap` and `dtap_prepend` with every link, and up to 281 octets.

C has room for 512 octets. `msgb_put()` aborts for more, as `OSMO_ASSERT()` does for an IMSI
over 32 characters, so there is no record of those.

### Recorded C behavior

- **Long messages:** the length octet of the BSSAP header wraps past 255 octets. Builders
  that take a layer 3 message also cut it to what its own wrapped length says.
- **CIPHER MODE COMPLETE:** has the whole layer 3 message, if it's over two octets long.
  TS 48.008 3.1.14.1 asks for its octets from the third. The L4 header is at the end of that
  element.
- **CLEAR COMMAND:** `gsm0808_create_clear_command()` sets the L3 header after the BSSAP
  header, the others at it.
- **LCLS-NOTIFICATION:** a break request comes with the status, though 3.2.1.93 allows one of
  them. A status of 0xff, not available, is sent, also in an LCLS-CONNECT-CONTROL-ACK.
- **Deprecated paging:** all LACs but the first are wrong.
- **IMSIs:** `gsm0808_create_paging2()` sends any, with 0 for what isn't a hex digit and up to
  16 digits. `gsm0808_create_common_id()` returns NULL for most that aren't valid, but cuts
  one of over 15 digits to 15.
- **Unchecked values:** classmarks of any length, causes of one octet with the extension
  bit, and A5/4 without a Kc128 are sent.
- **Broken LCLS:** an ASSIGNMENT REQUEST has the tag and unset length that the LCLS encoder
  leaves for a network ID that's too short.

## Handover messages

`handover_vector.c` covers the builders of the handover messages. Records are as for the
connection messages, whose helpers it shares through `message_records.h`. Cell identifiers,
the channel type and the encryption information are the values that C's encoders give. The
Old BSS to New BSS Information is four arguments: whether the struct is there, its three
flags, its Current Channel Type 2 and its PLMN. The sections are:

- `handover_required`, with every cause, kind of cell and set of optional elements, and lists
  of up to 127 LACs;
- `handover_required_reject`, with every cause;
- `handover_request`, with no optional element, each one, every two and all of them, every
  algorithm, kind of cell and length of the classmarks, and IMSIs that aren't valid;
- `handover_request_ack` for `gsm0808_create_handover_request_ack2()`, with every set of
  optional elements, and `handover_request_ack_old` for
  `gsm0808_create_handover_request_ack()`;
- `handover_command`, with layer 3 messages and information of up to 260 octets;
- `handover_detect` and `handover_succeeded`, which have no arguments;
- `handover_complete`, `handover_failure` and `handover_performed`, with every set of optional
  elements, and every cause for the last two.

There is no record with `more_items` unset and a field that needs it, which C's documentation
rules out, or with a classmark longer than its array.

### Recorded C behavior

- **RR Cause:** HANDOVER COMPLETE and HANDOVER FAILURE have it with a length octet, against
  TS 48.008 3.2.2.22 and C's definition table. ASSIGNMENT COMPLETE has it without.
- **Classmark 1:** HANDOVER REQUEST has it with a length octet, against 3.2.2.30 and the table.
- **Chosen channel:** `gsm0808_create_handover_complete()` and
  `gsm0808_create_handover_request_ack()` drop it.
- **Long messages:** wrap as the connection messages do. HANDOVER COMMAND cuts information of
  over 255 octets.
- **Missing elements:** HANDOVER REQUEST without a classmark and HANDOVER REQUEST ACKNOWLEDGE
  without a layer 3 message are sent, though these are mandatory.
- **IMSIs, classmarks, LCLS status and A5/4:** unchecked, as in the connection messages.

## Group calls

`group_call_vector.c` covers voice group and broadcast calls: the encoders and decoders of
their elements, and the builders of their messages. Messages are recorded as for handovers.
An encoder's record has its result and what it appended, and a decoder's the value it was
given, its result and what it read. `fields` has a struct's members in the order of the
declaration, with spare bits last. The sections are:

- `callref_encode`, `callref_decode`, and the same for `priority`, `flags`, `data_identity`
  and `requirement`, with every value of an octet, and every length up to a few over the
  right one;
- `talker_encode` with every number of bits from 0 to 136, and `talker_decode` with every
  first octet and up to 21 octets;
- `msisdn_encode`, also with numbers that aren't valid, and `msisdn_decode`, where `before` is
  the octet before the value;
- `setup`, `setup_ack` and `setup_refuse`;
- `assign_req`, with no optional element, each one, every two and all of them, and every kind
  of cell and list segment, `assign_res`, and `assign_fail`, whose `pools_present` is the flag
  of its list;
- `uplink_request`, also with mobile identities that aren't valid, `uplink_request_ack`,
  `uplink_request_cnf`, `uplink_app_data`, `uplink_release_ind`, `uplink_reject_cmd`,
  `uplink_release_cmd` and `uplink_seized_cmd`;
- `additional_info`, `area_cell_info`, `assign_stat`, `sms` and `notification_data`.

There is no record of `gsm0808_create_vgcs_queuing_ind()`, which no header declares and
libosmogsm doesn't export, or of lengths over the arrays in C's structs.

### Recorded C behavior

- **Message types:** `gsm0808_create_vgcs_vbs_area_cell_info()` sends that of a VGCS/VBS
  ASSIGNMENT REQUEST. `gsm0808_create_vgcs_sms()` sends none, and the identifier of a cell
  status for the SMS.
- **Circuit Pool List:** there if the Circuit Pool is, whatever `cpl_present` says.
- **Mobile Identity:** without its identifier and length in an UPLINK REQUEST.
- **List segments:** have a list's identifier and length inside, as in `segment_encode`.
- **MSISDN:** `gsm0808_dec_msisdn()` reads as many octets as the one before its argument says.
- **Additional octets:** refused with -22 in a group call reference, priority, feature flags
  and a talker identity, but not in a data identity.
- **Unchecked arguments:** an MSISDN that can't be encoded is left out of NOTIFICATION DATA,
  and codes, spare bits and short application data are sent as they are.
- **Long messages:** wrap as the connection messages do.

## Location services

`location_vector.c` covers the PERFORM LOCATION messages, the Location Type and LCS Cause that
BSSMAP shares with BSSMAP-LE (3GPP TS 49.031), and geographical areas (3GPP TS 23.032).
Coordinates are in micro-degrees and uncertainties in millimeters. The sections are:

- `lat_enc`, `lat_dec`, `lon_enc` and `lon_dec`, near 0 and both ends and in steps between,
  and the encoders also out of range;
- `unc_enc` with every step and the values next to it, and `unc_dec` of every octet;
- `gad_read` for `osmo_gad_raw_read()`, with every type at 1 to 20 octets, polygons of every
  number of points, and spare bits, and `gad_write` for `osmo_gad_raw_write()` with every
  first octet;
- `gad_enc`, and `gad_dec` with every first octet and every uncertainty code;
- `gad_name` and `gad_text`;
- `location_type_encode` and `location_type_dec`, and `lcs_cause_encode` and `lcs_cause_dec`,
  which have what a decoder wrote also when it fails;
- `location_request`, also with identities that aren't IMSIs or aren't valid,
  `location_response` and `location_abort`.

There is no record of `gsm0808_enc_lcs_cause()`, `osmo_gad_raw_to_str_buf()` or
`osmo_gad_raw_to_str_c()`, which libosmogsm doesn't export.

### Recorded C behavior

- **Poles:** 90 degrees north has the code 0, and south 0x800000, as the equator.
- **Western longitudes:** are rounded toward 0, so most have the next code to the east.
- **High accuracy ellipses:** have 16 octets, with an altitude the specification doesn't have.
- **Spare bits and additional octets:** a set spare bit of the uncertainty code, and any octet after
  an area, Location Type or LCS Cause, are refused with -22.
- **Location Type:** what was read stays after an error, and the GANSS methods are refused.
- **Unchecked arguments:** identities that aren't IMSIs and diagnostics of causes other than 5
  are left out, and reserved location types are sent.

## Provenance

Each runner checks the hashes of the sources, headers and upstream tests it lists. Each was
verified byte-for-byte against upstream revision
`d2886bf3e648284ec798947b87f70022cf64d643`.

The protocol harness replays upstream's `gsm29205_test` and the `test_dec_confusion` part of
`gsm0808_test` with the same calls, and records them, and `test_gsm0808_enc_cause`'s two
causes, with the source `upstream`. It fails unless the output it prints matches
`gsm29205_test.ok` and that part of `gsm0808_test.ok` byte for byte.

The cell identifier harness includes upstream's `gsm0808_test.c` whole. It runs the 21 cell
identifier tests there and fails unless their output matches `gsm0808_test.ok` byte for
byte. It records upstream's matching and conversion tables and its capture from an MSC with
the source `upstream`.

The channel harness also includes `gsm0808_test.c` whole, runs its LCLS, address, codec,
channel type, encryption and AMR tests and compares their output with `gsm0808_test.ok` in
the same way. It records upstream's channel types and AMR configurations with the source
`upstream`.

The message harness includes `gsm0808_test.c` whole too, runs its 24 tests of these builders
and compares their output with `gsm0808_test.ok`. Upstream has no tests of the handover,
group call and location builders, and of the group call elements only one of the MSISDN
encoder. The location harness fails unless the area of `gad_test` encodes as it does there.

## Fixtures

`tests/vectors/gsm0808/protocol_vectors.ndjson` starts with a metadata line, followed by one
section per kind of record. `tests/support/gsm0808_protocol_fixture.rs` pins an FNV-1a
fingerprint of the file and checks the sections, fields, provenance, result codes and that
failed decodes left their outputs alone.

`tests/vectors/gsm0808/cell_id_vectors.ndjson` has the same form, and
`tests/support/gsm0808_cell_id_fixture.rs` checks it in the same way. So does
`tests/support/gsm0808_channel_fixture.rs` for `tests/vectors/gsm0808/channel_vectors.ndjson`,
and `tests/support/gsm0808_message_fixture.rs` for
`tests/vectors/gsm0808/message_vectors.ndjson`,
`tests/vectors/gsm0808/handover_vectors.ndjson`,
`tests/vectors/gsm0808/group_call_vectors.ndjson` and
`tests/vectors/gsm0808/location_vectors.ndjson`, with the header of every message.

## Checking

```bash
./reference/gsm0808/run_protocol_vector.sh | cmp - tests/vectors/gsm0808/protocol_vectors.ndjson
./reference/gsm0808/run_cell_id_vector.sh | cmp - tests/vectors/gsm0808/cell_id_vectors.ndjson
./reference/gsm0808/run_channel_vector.sh | cmp - tests/vectors/gsm0808/channel_vectors.ndjson
./reference/gsm0808/run_message_vector.sh | cmp - tests/vectors/gsm0808/message_vectors.ndjson
./reference/gsm0808/run_handover_vector.sh | cmp - tests/vectors/gsm0808/handover_vectors.ndjson
./reference/gsm0808/run_group_call_vector.sh | cmp - tests/vectors/gsm0808/group_call_vectors.ndjson
./reference/gsm0808/run_location_vector.sh | cmp - tests/vectors/gsm0808/location_vectors.ndjson
```
