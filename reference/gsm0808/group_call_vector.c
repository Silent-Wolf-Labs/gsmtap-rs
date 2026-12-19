/*
 * Reference harness for libosmogsm's support of voice group and broadcast calls in BSSMAP
 * (3GPP TS 48.008): the encoders and decoders of their elements, and the builders of their
 * messages.
 *
 * Calls the API directly and writes NDJSON: a metadata line, then one section per function.
 * Builders are recorded as in message_vector.c. The record of an encoder has its result in
 * "rc" and what it appended in "out". The record of a decoder has the element's value in "in",
 * the result in "rc", and what it read, or "-" if it failed.
 *
 * "fields" has a struct's members as numbers in the order of the declaration, except that
 * spare bits come last. In a message the packed structs are their octets. A talker identity is
 * two arguments, its octets and its bits, and a mobile identity its type and its digits or
 * TMSI. A list segment is the sequence octet and the value C's encoder makes of its list.
 *
 * gsm0808_dec_msisdn() reads the octet before its argument, which "before" has. Zeros follow
 * the value, so that C reads no further than this buffer.
 *
 * Upstream tests only gsm0808_enc_msisdn() of these. There is no record of
 * gsm0808_create_vgcs_queuing_ind(), which no header declares and the library doesn't export.
 *
 * A message over C's 512 octets of room aborts in msgb_put(), so there is no record of those.
 * Nor is there for lengths over the arrays in C's structs, which would be read past their end.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#define _GNU_SOURCE
#include "message_records.h"

static const struct gsm0808_speech_codec hr3 = { .fi = true, .type = GSM0808_SCT_HR3, .cfg = 0x0002 };
static const struct gsm0808_speech_codec_list bad_codecs = {
	.codec = { { .fi = true, .type = 5 } }, .len = 1,
};
static const uint16_t long_causes[] = { 0x8000, 0x8041, 0xf0ff };
static const enum CELL_IDENT kinds[] = {
	CELL_IDENT_WHOLE_GLOBAL, CELL_IDENT_LAC_AND_CI, CELL_IDENT_CI, CELL_IDENT_NO_CELL,
	CELL_IDENT_LAI_AND_LAC, CELL_IDENT_LAC, CELL_IDENT_BSS,
};

static void optional_octet(const char *key, bool present, uint8_t octet)
{
	hex_arg(key, present ? &octet : NULL, 1);
}

static void optional_number(const char *key, bool present, unsigned value)
{
	if (present)
		number_arg(key, value);
	else
		text_arg(key, "-");
}

static void cell_arg(bool present, const struct gsm0808_cell_id *cell)
{
	struct msgb *msg;

	if (!present) {
		text_arg("cell_id", "-");
		return;
	}
	msg = msgb_alloc(512, "arg");
	element_arg("cell_id", msg, gsm0808_enc_cell_id(msg, cell));
}

static struct gsm0808_cell_id cell_id(enum CELL_IDENT discr)
{
	const struct gsm0808_cell_id_list2 cil = cell_list(discr, 2);

	return (struct gsm0808_cell_id){ .id_discr = discr, .id = cil.id_list[1] };
}

/* A list's kind has cells or it doesn't. */
static bool bare(enum CELL_IDENT kind)
{
	return kind == CELL_IDENT_BSS || kind == CELL_IDENT_NO_CELL;
}

static void talker_args(bool present, const struct gsm0808_talker_identity *ti)
{
	hex_arg("talker", present ? ti->talker_id : NULL, (ti->id_bits + 7) / 8);
	optional_number("bits", present, ti->id_bits);
}

static struct gsm0808_talker_identity talker(unsigned bits)
{
	struct gsm0808_talker_identity ti = { .id_bits = bits };

	memcpy(ti.talker_id, pattern, (bits + 7) / 8);
	return ti;
}

static const unsigned talker_bits[] = { 0, 1, 4, 7, 8, 9, 31, 32, 60, 64, 127, 128, 135, 136 };

static struct gsm0808_layer_3_information layer3(unsigned len)
{
	struct gsm0808_layer_3_information l3 = { .l3_len = len };

	memcpy(l3.l3, pattern, len);
	return l3;
}

/* ---- Elements ---- */

/* Ends the record of an encoder. */
static void encoded(struct msgb *msg, int rc)
{
	printf(",\"rc\":\"%d\"", rc);
	finish(msg);
}

/* The start of a decoder's record. C is given a copy that ends with the value. */
static uint8_t *decode_start(const char *kind, const uint8_t *value, size_t len)
{
	uint8_t *copy = malloc(len ? len : 1);

	memcpy(copy, value, len);
	start(kind);
	hex_arg("in", value, len);
	return copy;
}

static void decoded(int rc)
{
	printf(",\"rc\":\"%d\"", rc);
}

static void no_fields(void)
{
	text_arg("fields", "-");
}

static void callref_fields(const struct gsm0808_group_callref *gc)
{
	printf(",\"fields\":\"%u.%u.%u.%u.%u.%u.%u.%u.%u\"", gc->call_ref_hi[0], gc->call_ref_hi[1],
	       gc->call_ref_hi[2], gc->call_priority, gc->af, gc->sf, gc->call_ref_lo, gc->ciphering_info,
	       gc->spare);
}

static void priority_fields(const struct gsm0808_priority *p)
{
	printf(",\"fields\":\"%u.%u.%u.%u.%u\"", p->pvi, p->qa, p->priority_level, p->pci, p->spare);
}

static void flags_fields(const struct gsm0808_vgcs_feature_flags *ff)
{
	printf(",\"fields\":\"%u.%u.%u.%u.%u.%u\"", ff->tp_ind, ff->as_ind_circuit, ff->as_ind_link,
	       ff->bss_res, ff->tcp, ff->spare);
}

static void identity_fields(const struct gsm0808_data_identity *di)
{
	printf(",\"fields\":\"%u.%u.%u\"", di->ai, di->di, di->dp);
}

/* An encoder of a packed struct: one record for each value of one of its octets. */
#define SWEEP_ENCODE(KIND, TYPE, FIELDS, ENCODE, BASE, OCTET)					\
	for (unsigned octet = 0; octet <= 0xff; octet++) {					\
		struct TYPE value;								\
		struct msgb *msg = msgb_alloc(64, "element");					\
		uint8_t octets[sizeof(value)];							\
		memcpy(octets, BASE, sizeof(octets));						\
		octets[OCTET] = octet;								\
		memcpy(&value, octets, sizeof(value));						\
		start(KIND);									\
		FIELDS(&value);									\
		encoded(msg, ENCODE(msg, &value));						\
	}

/* Its decoder, which must leave the struct alone if it fails. */
#define DECODE(KIND, TYPE, FIELDS, DECODER, VALUE, LEN) do {					\
		struct TYPE value, untouched;							\
		uint8_t *copy = decode_start(KIND, VALUE, LEN);					\
		int rc;										\
		memset(&value, 0xa5, sizeof(value));						\
		memset(&untouched, 0xa5, sizeof(value));					\
		rc = DECODER(&value, copy, LEN);						\
		decoded(rc);									\
		if (rc >= 0) {									\
			FIELDS(&value);								\
		} else {									\
			CHECK(!memcmp(&value, &untouched, sizeof(value)));			\
			no_fields();								\
		}										\
		free(copy);									\
		finish(NULL);									\
	} while (0)

#define SWEEP_DECODE(KIND, TYPE, FIELDS, DECODER, BASE, OCTET)					\
	for (unsigned len = 0; len <= sizeof(struct TYPE) + 3; len++)				\
		DECODE(KIND, TYPE, FIELDS, DECODER, pattern, len);				\
	for (unsigned octet = 0; octet <= 0xff; octet++) {					\
		uint8_t octets[sizeof(struct TYPE)];						\
		memcpy(octets, BASE, sizeof(octets));						\
		octets[OCTET] = octet;								\
		DECODE(KIND, TYPE, FIELDS, DECODER, octets, sizeof(octets));			\
	}

static const uint8_t callref_octets[] = { 0x12, 0x34, 0x56, 0xb5, 0x30 };

static void sweep_packed(void)
{
	static const uint8_t zero[1];

	SWEEP_ENCODE("callref_encode", gsm0808_group_callref, callref_fields, gsm0808_enc_group_callref,
		     callref_octets, 3)
	SWEEP_ENCODE("callref_encode", gsm0808_group_callref, callref_fields, gsm0808_enc_group_callref,
		     callref_octets, 4)
	SWEEP_DECODE("callref_decode", gsm0808_group_callref, callref_fields, gsm0808_dec_group_callref,
		     callref_octets, 3)
	SWEEP_DECODE("callref_decode", gsm0808_group_callref, callref_fields, gsm0808_dec_group_callref,
		     callref_octets, 4)
	SWEEP_ENCODE("priority_encode", gsm0808_priority, priority_fields, gsm0808_enc_priority, zero, 0)
	SWEEP_DECODE("priority_decode", gsm0808_priority, priority_fields, gsm0808_dec_priority, zero, 0)
	SWEEP_ENCODE("flags_encode", gsm0808_vgcs_feature_flags, flags_fields,
		     gsm0808_enc_vgcs_feature_flags, zero, 0)
	SWEEP_DECODE("flags_decode", gsm0808_vgcs_feature_flags, flags_fields,
		     gsm0808_dec_vgcs_feature_flags, zero, 0)
	SWEEP_ENCODE("data_identity_encode", gsm0808_data_identity, identity_fields,
		     gsm0808_enc_data_identity, zero, 0)
	SWEEP_DECODE("data_identity_decode", gsm0808_data_identity, identity_fields,
		     gsm0808_dec_data_identity, zero, 0)
}

static void sweep_talker(void)
{
	for (unsigned bits = 0; bits <= 8 * TALKER_IDENTITY_MAXLEN; bits++) {
		const struct gsm0808_talker_identity ti = talker(bits);
		struct msgb *msg = msgb_alloc(64, "element");

		start("talker_encode");
		talker_args(true, &ti);
		encoded(msg, gsm0808_enc_talker_identity(msg, &ti));
	}
	for (unsigned len = 0; len <= TALKER_IDENTITY_MAXLEN + 4; len++)
		for (unsigned first = 0; first <= (len == 4 ? 0xff : 7); first += len == 4 ? 1 : 7) {
			uint8_t octets[32] = { first }, *copy;
			struct gsm0808_talker_identity ti;
			int rc;

			memcpy(octets + 1, pattern, sizeof(octets) - 1);
			copy = decode_start("talker_decode", octets, len);
			rc = gsm0808_dec_talker_identity(&ti, copy, len);
			decoded(rc);
			if (rc < 0)
				ti.id_bits = 0;
			talker_args(rc >= 0, &ti);
			free(copy);
			finish(NULL);
		}
}

static void sweep_requirement(void)
{
	for (unsigned octet = 0; octet <= 0xff; octet++) {
		struct msgb *msg = msgb_alloc(64, "element");

		start("requirement_encode");
		number_arg("fields", octet);
		encoded(msg, gsm0808_enc_assign_req(msg, octet));
	}
	for (unsigned octet = 0; octet <= 0xff + 3; octet++) {
		enum gsm0808_assignment_requirement ar = 0;
		const uint8_t octets[2] = { octet };
		size_t len = octet <= 0xff ? 1 : (octet & 1) * 2;
		uint8_t *copy = decode_start("requirement_decode", octets, len);
		int rc = gsm0808_dec_assign_req(&ar, copy, len);

		decoded(rc);
		if (rc >= 0)
			number_arg("fields", ar);
		else
			no_fields();
		free(copy);
		finish(NULL);
	}
}

static const char *const msisdns[] = {
	"", "1", "12", "49301234567", "123456789012345", "1234567890123456789", "12345678901234567890",
	"*#abc", "12x", "x", "12 34", "+4930", "12AB", "12d",
};

static void msisdn_encode(const char *msisdn)
{
	struct msgb *msg = msgb_alloc(64, "element");

	start("msisdn_encode");
	text_arg("msisdn", msisdn);
	encoded(msg, gsm0808_enc_msisdn(msg, msisdn));
}

static void msisdn_decode(uint8_t before, const uint8_t *value, size_t len)
{
	uint8_t buffer[512] = { before };
	char digits[MSISDN_MAXLEN + 1];
	int rc;

	memset(digits, 'G', sizeof(digits));
	memcpy(buffer + 1, value, len);
	start("msisdn_decode");
	hex_arg("before", &before, 1);
	hex_arg("in", value, len);
	rc = gsm0808_dec_msisdn(digits, (const char *)buffer + 1, len);
	decoded(rc);
	if (rc < 0)
		CHECK(digits[0] == 'G');
	text_arg("msisdn", rc < 0 ? "-" : digits);
	finish(NULL);
}

static void sweep_msisdn(void)
{
	static const uint8_t digits[] = {
		0x21, 0x43, 0x65, 0x87, 0x09, 0x21, 0x43, 0x65, 0x87, 0x09, 0x21, 0x43,
	};
	static const uint8_t befores[] = { 0, 1, 5, 10, 11, 200 };

	for (size_t i = 0; i < ARRAY_SIZE(msisdns); i++)
		msisdn_encode(msisdns[i]);
	msisdn_encode("123456789012345678901");
	/* As from a message, where the length is before the value. */
	for (size_t len = 0; len <= sizeof(digits); len++)
		msisdn_decode(len, digits, len);
	for (unsigned octet = 0; octet <= 0xff; octet++) {
		const uint8_t value[] = { 0x21, octet };

		msisdn_decode(2, value, 2);
	}
	/* With something else there. */
	for (size_t i = 0; i < ARRAY_SIZE(befores); i++)
		msisdn_decode(befores[i], digits, 6);
}

/* ---- Setup ---- */

static struct gsm0808_group_callref callref(void)
{
	struct gsm0808_group_callref gc;

	memcpy(&gc, callref_octets, sizeof(gc));
	return gc;
}

static const struct gsm0808_priority some_priority = { .pci = 1, .priority_level = 5, .qa = 1 };
static const struct gsm0808_vgcs_feature_flags some_flags = { .tp_ind = 1, .bss_res = 1 };

static void setup(const struct gsm0808_vgcs_vbs_setup *params)
{
	start("setup");
	hex_arg("callref", &params->callref, sizeof(params->callref));
	hex_arg("priority", params->priority_present ? &params->priority : NULL, 1);
	hex_arg("flags", params->vgcs_feature_flags_present ? &params->flags : NULL, 1);
	finish(gsm0808_create_vgcs_vbs_setup(params));
}

static void setup_ack(bool present, struct gsm0808_vgcs_feature_flags flags)
{
	const struct gsm0808_vgcs_vbs_setup_ack params = {
		.vgcs_feature_flags_present = present, .flags = flags,
	};

	start("setup_ack");
	hex_arg("flags", present ? &flags : NULL, 1);
	finish(gsm0808_create_vgcs_vbs_setup_ack(&params));
}

static void with_cause(const char *kind, uint16_t cause, struct msgb *(*create)(enum gsm0808_cause))
{
	start(kind);
	number_arg("cause", cause);
	finish(create(cause));
}

static void sweep_cause(const char *kind, struct msgb *(*create)(enum gsm0808_cause))
{
	for (unsigned cause = 0; cause <= 0xff; cause++)
		with_cause(kind, cause, create);
	for (size_t i = 0; i < ARRAY_SIZE(long_causes); i++)
		with_cause(kind, long_causes[i], create);
}

static void sweep_setup(void)
{
	for (unsigned mask = 0; mask < 4; mask++) {
		const struct gsm0808_vgcs_vbs_setup params = {
			.callref = callref(),
			.priority_present = mask & 1, .priority = some_priority,
			.vgcs_feature_flags_present = mask & 2, .flags = some_flags,
		};
		setup(&params);
	}
	setup(&(struct gsm0808_vgcs_vbs_setup){});
	setup_ack(false, some_flags);
	for (unsigned flags = 0; flags < 32; flags++) {
		struct gsm0808_vgcs_feature_flags ff;

		memset(&ff, flags, sizeof(ff));
		setup_ack(true, ff);
	}
	sweep_cause("setup_refuse", gsm0808_create_vgcs_vbs_setup_refuse);
}

/* ---- Assignment ---- */

static struct gsm0808_cell_id_list_segment segment(enum CELL_IDENT kind, unsigned len)
{
	return (struct gsm0808_cell_id_list_segment){
		.seq_last = 2, .seq_number = 1, .cil = cell_list(kind, bare(kind) ? 0 : len),
	};
}

static void segment_arg(const char *key, bool present, const struct gsm0808_cell_id_list_segment *s)
{
	struct msgb *msg;

	if (!present) {
		text_arg(key, "-");
		return;
	}
	msg = msgb_alloc(2048, "arg");
	gsm0808_enc_cell_id_list2(msg, &s->cil);
	msg->data[1] = s->seq_last << 4 | s->seq_number;
	hex_arg(key, msg->data + 1, msg->len - 1);
	msgb_free(msg);
}

static void channel_type_arg(const struct gsm0808_channel_type *ct)
{
	struct msgb *msg = msgb_alloc(512, "arg");

	element_arg("channel_type", msg, gsm0808_enc_channel_type(msg, ct));
}

static const struct gsm0808_channel_type channel_types[] = {
	{ .ch_indctr = GSM0808_CHAN_SPEECH, .ch_rate_type = GSM0808_SPEECH_FULL_BM,
	  .perm_spch = { GSM0808_PERM_FR1 }, .perm_spch_len = 1 },
	{ .ch_indctr = GSM0808_CHAN_SPEECH, .ch_rate_type = GSM0808_SPEECH_HALF_PREF,
	  .perm_spch = { GSM0808_PERM_HR3, GSM0808_PERM_FR3 }, .perm_spch_len = 2 },
	{ .ch_indctr = GSM0808_CHAN_SIGN, .ch_rate_type = GSM0808_SIGN_ANY },
};

static void assign_req(const struct gsm0808_vgcs_vbs_assign_req *params)
{
	struct msgb *msg;
	const uint8_t cic[] = { params->cic >> 8, params->cic };

	start("assign_req");
	channel_type_arg(&params->channel_type);
	number_arg("requirement", params->ass_req);
	cell_arg(true, &params->cell_identifier);
	hex_arg("callref", &params->callref, sizeof(params->callref));
	hex_arg("priority", params->priority_present ? &params->priority : NULL, 1);
	hex_arg("circuit", params->cic_present ? cic : NULL, 2);
	optional_octet("dtx", params->downlink_dtx_flag_present, params->downlink_dtx_flag);
	if (params->encryption_information_present) {
		msg = msgb_alloc(512, "arg");
		element_arg("encryption", msg, gsm0808_enc_encrypt_info(msg, &params->encryption_information));
	} else {
		text_arg("encryption", "-");
	}
	hex_arg("vstk_rand", params->vstk_rand_present ? params->vstk_rand : NULL, 5);
	hex_arg("vstk", params->vstk_present ? params->vstk : NULL, 16);
	segment_arg("segment", params->cils_present, &params->cils);
	address_arg(params->aoip_transport_layer_present ? &params->aoip_transport_layer : NULL);
	optional_number("call_id", params->call_id_present, params->call_id);
	codecs_arg(params->codec_list_present ? &params->codec_list_msc_preferred : NULL);
	finish(gsm0808_create_vgcs_vbs_assign_req(params));
}

#define REQ_OPTIONS 10

static struct gsm0808_vgcs_vbs_assign_req base_req(unsigned mask, int family)
{
	struct gsm0808_vgcs_vbs_assign_req params = {
		.channel_type = channel_types[0],
		.ass_req = GSM0808_ASRQ_IMMEDIATE,
		.cell_identifier = cell_id(CELL_IDENT_WHOLE_GLOBAL),
		.callref = callref(),
		.priority_present = mask & 1, .priority = some_priority,
		.cic_present = mask & 2, .cic = 0x1234,
		.downlink_dtx_flag_present = mask & 4, .downlink_dtx_flag = GSM0808_DTX_FLAG_FORBID,
		.encryption_information_present = mask & 8,
		.encryption_information = {
			.perm_algo = { GSM0808_ALG_ID_A5_0, GSM0808_ALG_ID_A5_3 }, .perm_algo_len = 2,
			.key = { 1, 2, 3, 4, 5, 6, 7, 8 }, .key_len = 8,
		},
		.vstk_rand_present = mask & 16, .vstk_rand = { 0xfe, 0xdc, 0xba, 0x98, 0x70 },
		.vstk_present = mask & 32,
		.cils_present = mask & 64, .cils = segment(CELL_IDENT_LAC, 2),
		.aoip_transport_layer_present = mask & 128, .aoip_transport_layer = address(family),
		.call_id_present = mask & 256, .call_id = 0x01020304,
		.codec_list_present = mask & 512, .codec_list_msc_preferred = codecs(1, 1),
	};

	memcpy(params.vstk, pattern, sizeof(params.vstk));
	return params;
}

static void sweep_assign_req(void)
{
	struct gsm0808_vgcs_vbs_assign_req params = base_req(0, AF_INET);

	assign_req(&params);
	for (unsigned a = 0; a < REQ_OPTIONS; a++)
		for (unsigned b = a; b < REQ_OPTIONS; b++) {
			params = base_req(1 << a | 1 << b, b & 1 ? AF_INET6 : AF_INET);
			assign_req(&params);
		}
	params = base_req((1 << REQ_OPTIONS) - 1, AF_INET6);
	assign_req(&params);
	for (size_t i = 1; i < ARRAY_SIZE(channel_types); i++) {
		params = base_req(0, AF_INET);
		params.channel_type = channel_types[i];
		assign_req(&params);
	}
	for (unsigned requirement = 0; requirement <= 4; requirement++) {
		params = base_req(0, AF_INET);
		params.ass_req = requirement;
		assign_req(&params);
	}
	for (unsigned flag = 0; flag <= 2; flag++) {
		params = base_req(4, AF_INET);
		params.downlink_dtx_flag = flag;
		assign_req(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++) {
		params = base_req(0, AF_INET);
		params.cell_identifier = cell_id(kinds[i]);
		assign_req(&params);
		for (unsigned len = 0; len <= 3; len++) {
			params = base_req(64, AF_INET);
			params.cils = segment(kinds[i], len);
			assign_req(&params);
		}
	}
	/* A5/4, for which this message has no Kc128. */
	params = base_req(8, AF_INET);
	params.encryption_information.perm_algo[1] = GSM0808_ALG_ID_A5_4;
	assign_req(&params);
	/* Spare bits that aren't 0. */
	params = base_req(16, AF_INET);
	params.vstk_rand[4] = 0x7f;
	assign_req(&params);
	params = base_req(512, AF_INET);
	params.codec_list_msc_preferred = bad_codecs;
	assign_req(&params);
	/* Around the longest messages with C's segments, and with those of the specification. */
	for (unsigned len = 108; len <= 114; len++) {
		params = base_req(64, AF_INET);
		params.cils = segment(CELL_IDENT_LAC, len);
		assign_req(&params);
	}
	for (unsigned len = 222; len <= 228; len++) {
		params = base_req(512, AF_INET);
		params.codec_list_msc_preferred = codecs(0, len);
		assign_req(&params);
	}
}

static void assign_res(const struct gsm0808_vgcs_vbs_assign_res *params)
{
	const uint8_t cic[] = { params->cic >> 8, params->cic };

	start("assign_res");
	channel_type_arg(&params->channel_type);
	cell_arg(true, &params->cell_identifier);
	optional_octet("chosen_channel", params->chosen_channel_present, params->chosen_channel);
	hex_arg("circuit", params->cic_present ? cic : NULL, 2);
	optional_octet("pool", params->circuit_pool_present, params->circuit_pool);
	address_arg(params->aoip_transport_layer_present ? &params->aoip_transport_layer : NULL);
	codec_arg(params->codec_present ? &params->codec_msc_chosen : NULL);
	optional_number("call_id", params->call_id_present, params->call_id);
	finish(gsm0808_create_vgcs_vbs_assign_res(params));
}

static void sweep_assign_res(void)
{
	struct gsm0808_vgcs_vbs_assign_res params;
	const struct gsm0808_vgcs_vbs_assign_res base = {
		.channel_type = channel_types[0], .cell_identifier = cell_id(CELL_IDENT_WHOLE_GLOBAL),
	};

	for (unsigned mask = 0; mask < 64; mask++) {
		params = base;
		params.chosen_channel_present = mask & 1;
		params.chosen_channel = 0x98;
		params.cic_present = mask & 2;
		params.cic = 0x1234;
		params.circuit_pool_present = mask & 4;
		params.circuit_pool = 27;
		params.aoip_transport_layer_present = mask & 8;
		params.aoip_transport_layer = address(mask & 1 ? AF_INET6 : AF_INET);
		params.codec_present = mask & 16;
		params.codec_msc_chosen = hr3;
		params.call_id_present = mask & 32;
		params.call_id = 0xfffffffe;
		assign_res(&params);
	}
	for (size_t i = 1; i < ARRAY_SIZE(channel_types); i++) {
		params = base;
		params.channel_type = channel_types[i];
		assign_res(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++) {
		params = base;
		params.cell_identifier = cell_id(kinds[i]);
		assign_res(&params);
	}
	params = base;
	params.codec_present = true;
	params.codec_msc_chosen = bad_codec;
	assign_res(&params);
}

static void assign_fail(const struct gsm0808_vgcs_vbs_assign_fail *params)
{
	start("assign_fail");
	number_arg("cause", params->cause);
	optional_octet("pool", params->circuit_pool_present, params->circuit_pool);
	/* The list, and whether its own flag is set. */
	number_arg("pools_present", params->cpl_present);
	hex_arg("pools", params->cpl.pool, params->cpl.list_len);
	codecs_arg(params->codec_list_present ? &params->codec_list_bss_supported : NULL);
	finish(gsm0808_create_vgcs_vbs_assign_fail(params));
}

static void sweep_assign_fail(void)
{
	struct gsm0808_vgcs_vbs_assign_fail params = {};

	for (unsigned cause = 0; cause <= 0xff; cause++) {
		params.cause = cause;
		assign_fail(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(long_causes); i++) {
		params.cause = long_causes[i];
		assign_fail(&params);
	}
	for (unsigned mask = 0; mask < 8; mask++)
		for (unsigned len = 0; len <= 3; len++) {
			params = (struct gsm0808_vgcs_vbs_assign_fail){
				.cause = GSM0808_CAUSE_CIRCUIT_POOL_MISMATCH,
				.circuit_pool_present = mask & 1, .circuit_pool = 1,
				.cpl_present = mask & 2, .cpl = { .pool = { 3, 27, 9 }, .list_len = len },
				.codec_list_present = mask & 4, .codec_list_bss_supported = codecs(1, 1),
			};
			assign_fail(&params);
		}
	for (unsigned len = 244; len <= CIRCUIT_POOL_LIST_MAXLEN; len++) {
		params = (struct gsm0808_vgcs_vbs_assign_fail){
			.cause = GSM0808_CAUSE_CIRCUIT_POOL_MISMATCH,
			.circuit_pool_present = true, .circuit_pool = 1, .cpl_present = true,
		};
		params.cpl.list_len = len;
		memcpy(params.cpl.pool, pattern, len);
		assign_fail(&params);
	}
	params = (struct gsm0808_vgcs_vbs_assign_fail){
		.codec_list_present = true, .codec_list_bss_supported = bad_codecs,
	};
	assign_fail(&params);
}

/* ---- Uplink ---- */

static void uplink_request(const struct gsm0808_uplink_request *params)
{
	const struct osmo_mobile_identity *mi = &params->mi;

	start("uplink_request");
	optional_octet("talker_priority", params->talker_priority_present, params->talker_priority);
	cell_arg(params->cell_identifier_present, &params->cell_identifier);
	hex_arg("message", params->l3_present ? params->l3.l3 : NULL, params->l3.l3_len);
	if (!params->mi_present)
		text_arg("mi", "-");
	else if (mi->type == GSM_MI_TYPE_TMSI)
		printf(",\"mi\":\"%u.%u\"", mi->type, mi->tmsi);
	else
		printf(",\"mi\":\"%u.%s\"", mi->type, mi->imsi);
	finish(gsm0808_create_uplink_request(params));
}

/* The digits are in a union, so this is right for every type that has them. */
static struct osmo_mobile_identity identity(uint8_t type, const char *digits)
{
	struct osmo_mobile_identity mi = { .type = type };

	CHECK(strlen(digits) < sizeof(mi.imeisv));
	strcpy(mi.imeisv, digits);
	return mi;
}

static const uint8_t priorities[] = { 0, 1, 2, 3, 4, 0xff };

static void sweep_uplink_request(void)
{
	const struct osmo_mobile_identity identities[] = {
		identity(GSM_MI_TYPE_IMSI, "001010"), identity(GSM_MI_TYPE_IMSI, "0010101234567"),
		identity(GSM_MI_TYPE_IMSI, "00101012345678"), identity(GSM_MI_TYPE_IMSI, "00101"),
		identity(GSM_MI_TYPE_IMSI, "00101012345678a"), identity(GSM_MI_TYPE_IMSI, ""),
		identity(GSM_MI_TYPE_IMEI, "35209900176148"), identity(GSM_MI_TYPE_IMEI, "352099001761481"),
		identity(GSM_MI_TYPE_IMEI, "3520990017614"), identity(GSM_MI_TYPE_IMEISV, "3520990017614823"),
		identity(GSM_MI_TYPE_IMEISV, "352099001761482"), { .type = GSM_MI_TYPE_TMSI, .tmsi = 0x1234fedc },
		{ .type = GSM_MI_TYPE_NONE }, { .type = 5 },
	};
	struct gsm0808_uplink_request params;

	for (unsigned mask = 0; mask < 16; mask++) {
		params = (struct gsm0808_uplink_request){
			.talker_priority_present = mask & 1,
			.talker_priority = GSM0808_TALKER_PRIORITY_PRIVILEGED,
			.cell_identifier_present = mask & 2, .cell_identifier = cell_id(CELL_IDENT_CI),
			.l3_present = mask & 4, .l3 = layer3(5),
			.mi_present = mask & 8, .mi = identity(GSM_MI_TYPE_IMSI, "001010123456789"),
		};
		uplink_request(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(priorities); i++) {
		params = (struct gsm0808_uplink_request){
			.talker_priority_present = true, .talker_priority = priorities[i],
		};
		uplink_request(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++) {
		params = (struct gsm0808_uplink_request){
			.cell_identifier_present = true, .cell_identifier = cell_id(kinds[i]),
		};
		uplink_request(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(identities); i++) {
		params = (struct gsm0808_uplink_request){ .mi_present = true, .mi = identities[i] };
		uplink_request(&params);
	}
	/* Around the longest messages without the identity's two octets, and with them. */
	for (unsigned len = 0; len <= LAYER_3_INFORMATION_MAXLEN; len += len < 238 ? 119 : 1) {
		params = (struct gsm0808_uplink_request){
			.l3_present = true, .l3 = layer3(len),
			.mi_present = true, .mi = identity(GSM_MI_TYPE_IMSI, "001010123456789"),
		};
		uplink_request(&params);
		params.mi_present = false;
		uplink_request(&params);
	}
}

static void uplink_request_ack(const struct gsm0808_uplink_request_ack *params)
{
	start("uplink_request_ack");
	optional_octet("talker_priority", params->talker_priority_present, params->talker_priority);
	number_arg("emergency", params->emerg_set_ind_present);
	talker_args(params->talker_identity_present, &params->talker_identity);
	finish(gsm0808_create_uplink_request_ack(params));
}

static void sweep_uplink_request_ack(void)
{
	struct gsm0808_uplink_request_ack params;

	for (unsigned mask = 0; mask < 8; mask++) {
		params = (struct gsm0808_uplink_request_ack){
			.talker_priority_present = mask & 1,
			.talker_priority = GSM0808_TALKER_PRIORITY_EMERGENCY,
			.emerg_set_ind_present = mask & 2,
			.talker_identity_present = mask & 4, .talker_identity = talker(60),
		};
		uplink_request_ack(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(priorities); i++) {
		params = (struct gsm0808_uplink_request_ack){
			.talker_priority_present = true, .talker_priority = priorities[i],
		};
		uplink_request_ack(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(talker_bits); i++) {
		params = (struct gsm0808_uplink_request_ack){
			.talker_identity_present = true, .talker_identity = talker(talker_bits[i]),
		};
		uplink_request_ack(&params);
	}
}

static void uplink_request_cnf(enum CELL_IDENT kind, int bits, unsigned length)
{
	const struct gsm0808_uplink_request_cnf params = {
		.cell_identifier = cell_id(kind), .l3 = layer3(length),
		.talker_identity_present = bits >= 0, .talker_identity = talker(bits < 0 ? 0 : bits),
	};

	start("uplink_request_cnf");
	cell_arg(true, &params.cell_identifier);
	talker_args(params.talker_identity_present, &params.talker_identity);
	hex_arg("message", params.l3.l3, length);
	finish(gsm0808_create_uplink_request_cnf(&params));
}

static void uplink_app_data(enum CELL_IDENT kind, unsigned length, bool bt_ind)
{
	const struct gsm0808_uplink_app_data params = {
		.cell_identifier = cell_id(kind), .l3 = layer3(length), .bt_ind = bt_ind,
	};

	start("uplink_app_data");
	cell_arg(true, &params.cell_identifier);
	hex_arg("message", params.l3.l3, length);
	number_arg("transmitted", bt_ind);
	finish(gsm0808_create_uplink_app_data(&params));
}

static void sweep_uplink_layer3(void)
{
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++)
		for (int bits = -1; bits <= 60; bits += 61)
			uplink_request_cnf(kinds[i], bits, 5);
	for (size_t i = 0; i < ARRAY_SIZE(talker_bits); i++)
		uplink_request_cnf(CELL_IDENT_CI, talker_bits[i], 5);
	/* 8 octets around the message, so 247 of it are the most. */
	for (unsigned len = 0; len <= LAYER_3_INFORMATION_MAXLEN; len += len < 244 ? 61 : 1)
		uplink_request_cnf(CELL_IDENT_CI, -1, len);
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++)
		for (unsigned bt_ind = 0; bt_ind <= 1; bt_ind++)
			uplink_app_data(kinds[i], 5, bt_ind);
	/* 11 octets, so 244. */
	for (unsigned len = 0; len <= LAYER_3_INFORMATION_MAXLEN; len += len < 240 ? 60 : 1)
		uplink_app_data(CELL_IDENT_CI, len, true);
}

static void uplink_release_ind(uint16_t cause, bool present, uint8_t priority)
{
	const struct gsm0808_uplink_release_ind params = {
		.cause = cause, .talker_priority_present = present, .talker_priority = priority,
	};

	start("uplink_release_ind");
	number_arg("cause", cause);
	optional_octet("talker_priority", present, priority);
	finish(gsm0808_create_uplink_release_ind(&params));
}

static void uplink_reject_cmd(const struct gsm0808_uplink_reject_cmd *params)
{
	start("uplink_reject_cmd");
	number_arg("cause", params->cause);
	optional_octet("current", params->current_talker_priority_present, params->current_talker_priority);
	optional_octet("rejected", params->rejected_talker_priority_present, params->rejected_talker_priority);
	talker_args(params->talker_identity_present, &params->talker_identity);
	finish(gsm0808_create_uplink_reject_cmd(params));
}

static void uplink_seized_cmd(const struct gsm0808_uplink_seized_cmd *params)
{
	start("uplink_seized_cmd");
	number_arg("cause", params->cause);
	optional_octet("talker_priority", params->talker_priority_present, params->talker_priority);
	number_arg("emergency", params->emerg_set_ind_present);
	talker_args(params->talker_identity_present, &params->talker_identity);
	finish(gsm0808_create_uplink_seized_cmd(params));
}

static void sweep_uplink_commands(void)
{
	for (unsigned cause = 0; cause <= 0xff; cause++)
		uplink_release_ind(cause, false, 0);
	for (size_t i = 0; i < ARRAY_SIZE(long_causes); i++)
		uplink_release_ind(long_causes[i], true, 0);
	for (size_t i = 0; i < ARRAY_SIZE(priorities); i++)
		uplink_release_ind(GSM0808_CAUSE_CALL_CONTROL, true, priorities[i]);

	for (unsigned cause = 0; cause <= 0xff; cause++)
		uplink_reject_cmd(&(struct gsm0808_uplink_reject_cmd){ .cause = cause });
	for (size_t i = 0; i < ARRAY_SIZE(long_causes); i++)
		uplink_reject_cmd(&(struct gsm0808_uplink_reject_cmd){ .cause = long_causes[i] });
	for (unsigned mask = 0; mask < 8; mask++) {
		const struct gsm0808_uplink_reject_cmd params = {
			.cause = GSM0808_CAUSE_CALL_CONTROL,
			.current_talker_priority_present = mask & 1,
			.current_talker_priority = GSM0808_TALKER_PRIORITY_EMERGENCY,
			.rejected_talker_priority_present = mask & 2,
			.rejected_talker_priority = GSM0808_TALKER_PRIORITY_PRIVILEGED,
			.talker_identity_present = mask & 4, .talker_identity = talker(60),
		};
		uplink_reject_cmd(&params);
	}

	sweep_cause("uplink_release_cmd", gsm0808_create_uplink_release_cmd);

	for (unsigned cause = 0; cause <= 0xff; cause++)
		uplink_seized_cmd(&(struct gsm0808_uplink_seized_cmd){ .cause = cause });
	for (size_t i = 0; i < ARRAY_SIZE(long_causes); i++)
		uplink_seized_cmd(&(struct gsm0808_uplink_seized_cmd){ .cause = long_causes[i] });
	for (unsigned mask = 0; mask < 8; mask++) {
		const struct gsm0808_uplink_seized_cmd params = {
			.cause = GSM0808_CAUSE_CALL_CONTROL,
			.talker_priority_present = mask & 1,
			.talker_priority = GSM0808_TALKER_PRIORITY_PRIVILEGED,
			.emerg_set_ind_present = mask & 2,
			.talker_identity_present = mask & 4, .talker_identity = talker(60),
		};
		uplink_seized_cmd(&params);
	}
}

/* ---- The other messages ---- */

static void area_cell_info(const struct gsm0808_vgcs_vbs_area_cell_info *params)
{
	start("area_cell_info");
	segment_arg("segment", true, &params->cils);
	optional_number("requirement", params->ass_req_present, params->ass_req);
	finish(gsm0808_create_vgcs_vbs_area_cell_info(params));
}

static void sweep_area_cell_info(void)
{
	struct gsm0808_vgcs_vbs_area_cell_info params;

	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++)
		for (unsigned len = 0; len <= 3; len++)
			for (unsigned present = 0; present <= 1; present++) {
				params = (struct gsm0808_vgcs_vbs_area_cell_info){
					.cils = segment(kinds[i], len),
					.ass_req_present = present, .ass_req = len,
				};
				area_cell_info(&params);
			}
	for (unsigned number = 0; number <= 15; number++) {
		params = (struct gsm0808_vgcs_vbs_area_cell_info){ .cils = segment(CELL_IDENT_LAC, 1) };
		params.cils.seq_last = 15;
		params.cils.seq_number = number;
		area_cell_info(&params);
	}
	for (unsigned len = 120; len <= 127; len++) {
		params = (struct gsm0808_vgcs_vbs_area_cell_info){ .cils = segment(CELL_IDENT_LAC, len) };
		area_cell_info(&params);
	}
}

static void assign_stat(const struct gsm0808_vgcs_vbs_assign_stat *params)
{
	start("assign_stat");
	segment_arg("established", params->cils_est_present, &params->cils_est);
	segment_arg("to_be_established", params->cils_tbe_present, &params->cils_tbe);
	segment_arg("released", params->cils_rel_present, &params->cils_rel);
	segment_arg("not_established", params->cils_ne_present, &params->cils_ne);
	optional_octet("cell_status", params->cell_status_present, params->cell_status);
	finish(gsm0808_create_vgcs_vbs_assign_stat(params));
}

static void sweep_assign_stat(void)
{
	struct gsm0808_vgcs_vbs_assign_stat params;

	for (unsigned mask = 0; mask < 32; mask++) {
		params = (struct gsm0808_vgcs_vbs_assign_stat){
			.cils_est_present = mask & 1, .cils_est = segment(CELL_IDENT_LAC, 3),
			.cils_tbe_present = mask & 2, .cils_tbe = segment(CELL_IDENT_WHOLE_GLOBAL, 1),
			.cils_rel_present = mask & 4, .cils_rel = segment(CELL_IDENT_LAI_AND_LAC, 2),
			.cils_ne_present = mask & 8, .cils_ne = segment(CELL_IDENT_BSS, 0),
			.cell_status_present = mask & 16, .cell_status = GSM0808_CSTAT_RELEASED_NO_USER,
		};
		assign_stat(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++) {
		params = (struct gsm0808_vgcs_vbs_assign_stat){
			.cils_rel_present = true, .cils_rel = segment(kinds[i], 2),
		};
		assign_stat(&params);
	}
	for (unsigned status = 0; status <= 8; status++) {
		params = (struct gsm0808_vgcs_vbs_assign_stat){
			.cell_status_present = true, .cell_status = status,
		};
		assign_stat(&params);
	}
	for (unsigned len = 58; len <= 65; len++) {
		params = (struct gsm0808_vgcs_vbs_assign_stat){
			.cils_est_present = true, .cils_est = segment(CELL_IDENT_LAC, 62),
			.cils_ne_present = true, .cils_ne = segment(CELL_IDENT_LAC, len),
		};
		assign_stat(&params);
	}
}

static void sms(unsigned len)
{
	struct gsm0808_sms_to_vgcs params = { .sms_len = len };

	memcpy(params.sms, pattern, len);
	start("sms");
	hex_arg("message", params.sms, len);
	finish(gsm0808_create_vgcs_sms(&params));
}

static void notification_data(unsigned len, uint8_t identity, const char *msisdn)
{
	struct gsm0808_notification_data params = {
		.app_data = { .data_len = len }, .msisdn_present = msisdn,
	};

	memcpy(params.app_data.data, pattern, len);
	memcpy(&params.data_ident, &identity, sizeof(params.data_ident));
	if (msisdn)
		OSMO_STRLCPY_ARRAY(params.msisdn, msisdn);
	start("notification_data");
	hex_arg("data", params.app_data.data, len);
	hex_arg("data_identity", &identity, 1);
	text_arg("msisdn", msisdn ? msisdn : "-");
	finish(gsm0808_create_notification_data(&params));
}

int main(void)
{
	fill_pattern();
	printf("{\"schema\":\"gsm0808_group_call-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	sweep_packed();
	sweep_talker();
	sweep_requirement();
	sweep_msisdn();
	sweep_setup();
	sweep_assign_req();
	sweep_assign_res();
	sweep_assign_fail();
	sweep_uplink_request();
	sweep_uplink_request_ack();
	sweep_uplink_layer3();
	sweep_uplink_commands();
	for (size_t i = 0; i < ARRAY_SIZE(talker_bits); i++) {
		const struct gsm0808_talker_identity ti = talker(talker_bits[i]);

		start("additional_info");
		talker_args(true, &ti);
		finish(gsm0808_create_vgcs_additional_info(&ti));
	}
	sweep_area_cell_info();
	sweep_assign_stat();
	for (unsigned len = 0; len <= SMS_TO_VGCS_MAXLEN; len += len < 248 ? 31 : 1)
		sms(len);
	for (unsigned len = 0; len <= APP_DATA_MAXLEN; len++)
		notification_data(len, 0x86, NULL);
	for (size_t i = 0; i < ARRAY_SIZE(msisdns); i++)
		notification_data(APP_DATA_MAXLEN, 0x23, msisdns[i]);
	return EXIT_SUCCESS;
}
