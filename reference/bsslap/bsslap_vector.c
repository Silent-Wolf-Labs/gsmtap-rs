/*
 * Reference harness for libosmogsm's BSSLAP (3GPP TS 48.071): osmo_bsslap_enc(),
 * osmo_bsslap_dec() and osmo_bsslap_msgt_names.
 *
 * Calls the API directly and writes NDJSON: a metadata line, then one section per function.
 * Values are strings, "-" where there is none. The fields of a message are those its
 * member of C's union has. A decode has what C wrote also when it fails, and C's struct
 * osmo_bsslap_err.
 *
 * Each decode also runs without an error pointer, and has to give the same result.
 *
 * There is no record of osmo_bsslap_iei_names, which libosmogsm doesn't export.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <talloc.h>

#include <osmocom/core/msgb.h>
#include <osmocom/core/utils.h>
#include <osmocom/gsm/bsslap.h>

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"

static void fail(const char *what)
{
	fprintf(stderr, "reference expectation failed: %s\n", what);
	exit(EXIT_FAILURE);
}

#define CHECK(condition) do { if (!(condition)) fail(#condition); } while (0)

static void hex(const char *key, const void *data, size_t length)
{
	printf(",\"%s\":\"", key);
	for (size_t i = 0; i < length; i++)
		printf("%02x", ((const uint8_t *)data)[i]);
	printf("\"");
}

static void number(const char *key, int value)
{
	printf(",\"%s\":\"%d\"", key, value);
}

static void none(const char *key)
{
	printf(",\"%s\":\"-\"", key);
}

/* ---- Messages ---- */

/* The fields of every message. */
struct fields {
	uint16_t cell_id;
	uint8_t ta;
	uint8_t chan_desc[3];
	uint8_t cause;
};

static const struct fields sample = {
	.cell_id = 0x1234, .ta = 42, .chan_desc = { 0x0a, 0xb2, 0xf5 }, .cause = 4,
};

static struct bsslap_pdu pdu(uint8_t msg_type, const struct fields *f)
{
	struct bsslap_pdu pdu = { .msg_type = msg_type };

	switch (msg_type) {
	case BSSLAP_MSGT_TA_RESPONSE:
		pdu.ta_response.cell_id = f->cell_id;
		pdu.ta_response.ta = f->ta;
		break;
	case BSSLAP_MSGT_REJECT:
		pdu.reject = f->cause;
		break;
	case BSSLAP_MSGT_RESET:
		pdu.reset.cell_id = f->cell_id;
		pdu.reset.ta = f->ta;
		memcpy(&pdu.reset.chan_desc, f->chan_desc, 3);
		pdu.reset.cause = f->cause;
		break;
	case BSSLAP_MSGT_ABORT:
		pdu.abort = f->cause;
		break;
	case BSSLAP_MSGT_TA_LAYER3:
		pdu.ta_layer3.ta = f->ta;
		break;
	default:
		break;
	}
	return pdu;
}

static void fields_out(const struct bsslap_pdu *pdu)
{
	int cell_id = -1, ta = -1, cause = -1;
	const void *chan_desc = NULL;

	switch (pdu->msg_type) {
	case BSSLAP_MSGT_TA_RESPONSE:
		cell_id = pdu->ta_response.cell_id;
		ta = pdu->ta_response.ta;
		CHECK(!pdu->ta_response.more_items);
		break;
	case BSSLAP_MSGT_REJECT:
		cause = pdu->reject;
		break;
	case BSSLAP_MSGT_RESET:
		cell_id = pdu->reset.cell_id;
		ta = pdu->reset.ta;
		chan_desc = &pdu->reset.chan_desc;
		cause = pdu->reset.cause;
		CHECK(!pdu->reset.more_items);
		break;
	case BSSLAP_MSGT_ABORT:
		cause = pdu->abort;
		break;
	case BSSLAP_MSGT_TA_LAYER3:
		ta = pdu->ta_layer3.ta;
		CHECK(!pdu->ta_layer3.more_items);
		break;
	default:
		break;
	}
	number("type", pdu->msg_type);
	cell_id < 0 ? none("cell_id") : number("cell_id", cell_id);
	ta < 0 ? none("ta") : number("ta", ta);
	chan_desc ? hex("chan_desc", chan_desc, 3) : none("chan_desc");
	cause < 0 ? none("cause") : number("cause", cause);
}

static void encode(uint8_t msg_type, const struct fields *f)
{
	const struct bsslap_pdu in = pdu(msg_type, f);
	struct msgb *msg = msgb_alloc(64, "encode");
	int rc;

	/* It appends. */
	msgb_put_u8(msg, 0xa5);
	rc = osmo_bsslap_enc(msg, &in);
	CHECK(msg->data[0] == 0xa5);
	printf("{\"kind\":\"encode\"");
	fields_out(&in);
	number("rc", rc);
	hex("out", msg->data + 1, msg->len - 1);
	printf("}\n");
	msgb_free(msg);
}

static void decode(const uint8_t *data, size_t len)
{
	/* A copy that ends where the message does, for sanitizers. */
	uint8_t *in = malloc(len ? len : 1);
	struct bsslap_pdu out, again;
	struct osmo_bsslap_err *err = (void *)0x1;
	void *ctx = talloc_named_const(NULL, 0, "decode");
	int rc;

	CHECK(in && ctx);
	memcpy(in, data, len);
	memset(&out, 0x55, sizeof(out));
	memset(&again, 0x55, sizeof(again));
	rc = osmo_bsslap_dec(&out, &err, ctx, in, len);
	CHECK(osmo_bsslap_dec(&again, NULL, NULL, in, len) == rc);
	CHECK(!memcmp(&out, &again, sizeof(out)));
	CHECK(!err == !rc);

	printf("{\"kind\":\"decode\"");
	hex("in", in, len);
	number("rc", rc);
	fields_out(&out);
	if (err) {
		number("err_rc", err->rc);
		number("err_type", err->msg_type);
		number("err_iei", err->iei);
		number("err_cause", err->cause);
		printf(",\"log\":\"%s\"", err->logmsg);
	} else {
		none("err_rc");
		none("err_type");
		none("err_iei");
		none("err_cause");
		none("log");
	}
	printf("}\n");
	talloc_free(ctx);
	free(in);
}

/* ---- Messages in octets ---- */

struct octets {
	size_t len;
	uint8_t data[1024];
};

static void add(struct octets *to, const void *data, size_t len)
{
	CHECK(to->len + len <= sizeof(to->data));
	memcpy(to->data + to->len, data, len);
	to->len += len;
}

#define ADD(to, ...) do { \
		const uint8_t octets_[] = { __VA_ARGS__ }; \
		add(to, octets_, sizeof(octets_)); \
	} while (0)

static void decode_octets(const struct octets *msg)
{
	decode(msg->data, msg->len);
}

/* The mandatory elements, in the order that Reset has. */
static const struct { size_t len; uint8_t data[4]; } elements[] = {
	{ 3, { BSSLAP_IEI_CELL_ID, 0x12, 0x34 } },
	{ 2, { BSSLAP_IEI_TA, 42 } },
	{ 4, { BSSLAP_IEI_CHAN_DESC, 0x0a, 0xb2, 0xf5 } },
	{ 2, { BSSLAP_IEI_CAUSE, 4 } },
};
enum { CELL_ID = 1, TA = 2, CHAN_DESC = 4, CAUSE = 8, ALL = 15 };

static const struct { uint8_t msg_type; unsigned needs; } messages[] = {
	{ BSSLAP_MSGT_TA_REQUEST, 0 },
	{ BSSLAP_MSGT_TA_RESPONSE, CELL_ID | TA },
	{ BSSLAP_MSGT_REJECT, CAUSE },
	{ BSSLAP_MSGT_RESET, ALL },
	{ BSSLAP_MSGT_ABORT, CAUSE },
	{ BSSLAP_MSGT_TA_LAYER3, TA },
};

static struct octets message(uint8_t msg_type, unsigned which)
{
	struct octets msg = { .len = 1, .data = { msg_type } };

	for (size_t i = 0; i < ARRAY_SIZE(elements); i++)
		if (which & (1 << i))
			add(&msg, elements[i].data, elements[i].len);
	return msg;
}

/*
 * Appends an element that isn't mandatory anywhere, as TS 48.071 clause 5 has it, not as C's
 * table does. Returns false if there is none with this identifier.
 */
static bool add_optional(struct octets *msg, uint8_t iei)
{
	uint8_t value[16];

	for (size_t i = 0; i < sizeof(value); i++)
		value[i] = 0x11 * (i + 1);
	switch (iei) {
	case BSSLAP_IEI_MEAS_REP:
		ADD(msg, iei, 16);
		add(msg, value, 16);
		break;
	case BSSLAP_IEI_RRLP_FLAG:
	case BSSLAP_IEI_CIPH_MODE_SET:
	case BSSLAP_IEI_CHAN_MODE:
		ADD(msg, iei, 1);
		break;
	case BSSLAP_IEI_MS_POWER:
	case BSSLAP_IEI_DELTA_TIMER:
	case BSSLAP_IEI_POLLING_REPETITION:
	case BSSLAP_IEI_TFI:
		ADD(msg, iei, 5);
		break;
	case BSSLAP_IEI_CONCUR_POS_PROC_F:
		ADD(msg, iei, 0xff);
		break;
	case BSSLAP_IEI_RRLP:
		ADD(msg, iei, 0, 3, 0x20, 0x01, 0x02);
		break;
	case BSSLAP_IEI_CELL_ID_LIST:
		ADD(msg, iei, 5, 1, 0x00, 0x17, 0x00, 0x2a);
		break;
	case BSSLAP_IEI_ENH_MEAS_REP:
	case BSSLAP_IEI_FREQ_LIST:
	case BSSLAP_IEI_MR_CONFIG:
		ADD(msg, iei, 3);
		add(msg, value, 3);
		break;
	case BSSLAP_IEI_LAC:
	case BSSLAP_IEI_TBF_START_TIME:
	case BSSLAP_IEI_PWRUP_START_TIME:
		ADD(msg, iei, 0x00, 0x17);
		break;
	case BSSLAP_IEI_SERVING_CELL_ID:
		ADD(msg, iei, 3, 2, 0x12, 0x34);
		break;
	case BSSLAP_IEI_ENCR_KEY:
		ADD(msg, iei);
		add(msg, value, 8);
		break;
	case BSSLAP_IEI_PACKET_CHAN_DESC:
	case BSSLAP_IEI_TLLI:
		ADD(msg, iei);
		add(msg, value, 4);
		break;
	case BSSLAP_IEI_LONG_ENCR_KEY:
		ADD(msg, iei);
		add(msg, value, 16);
		break;
	default:
		return false;
	}
	return true;
}

/* ---- Sections ---- */

static void names(void)
{
	for (unsigned code = 0; code <= 0xff; code++)
		printf("{\"kind\":\"name\",\"type\":\"%u\",\"text\":\"%s\"}\n", code,
		       osmo_bsslap_msgt_name(code));
}

static void sweep_encode(void)
{
	struct fields f = sample;

	for (unsigned type = 0; type <= 0xff; type++)
		encode(type, &sample);
	for (unsigned octet = 0; octet <= 0xff; octet++) {
		f = sample;
		f.ta = octet;
		encode(BSSLAP_MSGT_TA_RESPONSE, &f);
		encode(BSSLAP_MSGT_TA_LAYER3, &f);
		f = sample;
		f.cause = octet;
		encode(BSSLAP_MSGT_REJECT, &f);
		encode(BSSLAP_MSGT_RESET, &f);
		encode(BSSLAP_MSGT_ABORT, &f);
		for (unsigned i = 0; i < 3; i++) {
			f = sample;
			f.chan_desc[i] = octet;
			encode(BSSLAP_MSGT_RESET, &f);
		}
	}
	for (unsigned bit = 0; bit <= 16; bit++) {
		f = sample;
		f.cell_id = (1 << bit) - 1;
		encode(BSSLAP_MSGT_TA_RESPONSE, &f);
		encode(BSSLAP_MSGT_RESET, &f);
	}
}

/* The message, and each of its beginnings. */
static void decode_cut(const struct octets *msg)
{
	for (size_t len = 1; len <= msg->len; len++)
		decode(msg->data, len);
}

/* The optional elements that TS 48.071 4.2 has in a message, in its order. */
static struct octets with_optional(size_t m)
{
	static const uint8_t common[] = {
		BSSLAP_IEI_MEAS_REP, BSSLAP_IEI_ENH_MEAS_REP, BSSLAP_IEI_CELL_ID_LIST,
	};
	static const uint8_t reset[] = {
		BSSLAP_IEI_LAC, BSSLAP_IEI_FREQ_LIST, BSSLAP_IEI_CHAN_MODE, BSSLAP_IEI_MR_CONFIG,
		BSSLAP_IEI_PACKET_CHAN_DESC, BSSLAP_IEI_TLLI, BSSLAP_IEI_TFI,
		BSSLAP_IEI_TBF_START_TIME, BSSLAP_IEI_ENCR_KEY, BSSLAP_IEI_CIPH_MODE_SET,
		BSSLAP_IEI_LONG_ENCR_KEY,
	};
	struct octets msg = message(messages[m].msg_type, messages[m].needs);

	for (size_t i = 0; i < ARRAY_SIZE(common); i++)
		CHECK(add_optional(&msg, common[i]));
	if (messages[m].msg_type == BSSLAP_MSGT_RESET)
		for (size_t i = 0; i < ARRAY_SIZE(reset); i++)
			CHECK(add_optional(&msg, reset[i]));
	if (messages[m].msg_type == BSSLAP_MSGT_TA_RESPONSE)
		CHECK(add_optional(&msg, BSSLAP_IEI_CONCUR_POS_PROC_F));
	return msg;
}

static void sweep_layout(void)
{
	struct octets msg;

	decode(NULL, 0);
	for (size_t m = 0; m < ARRAY_SIZE(messages); m++) {
		msg = message(messages[m].msg_type, messages[m].needs);
		decode_cut(&msg);
		if (messages[m].msg_type != BSSLAP_MSGT_REJECT &&
		    messages[m].msg_type != BSSLAP_MSGT_ABORT) {
			msg = with_optional(m);
			decode_cut(&msg);
		}
		/* With any of the mandatory elements missing, and with those of other messages. */
		for (unsigned which = 0; which <= ALL; which++) {
			msg = message(messages[m].msg_type, which);
			decode_octets(&msg);
		}
	}
	for (unsigned type = 0; type <= 0xff; type++) {
		msg = message(type, 0);
		decode_octets(&msg);
		msg = message(type, ALL);
		decode_octets(&msg);
	}
	/* In any order. */
	for (unsigned order = 0; order <= 0xff; order++) {
		unsigned seen = 0;

		msg = message(BSSLAP_MSGT_RESET, 0);
		for (unsigned i = 0; i < 4; i++) {
			const unsigned e = order >> (2 * i) & 3;

			seen |= 1 << e;
			add(&msg, elements[e].data, elements[e].len);
		}
		if (seen == ALL)
			decode_octets(&msg);
	}
	/* Twice, with other values. */
	msg = message(BSSLAP_MSGT_RESET, ALL);
	ADD(&msg, BSSLAP_IEI_CAUSE, 5, BSSLAP_IEI_CHAN_DESC, 1, 2, 3, BSSLAP_IEI_TA, 6,
	    BSSLAP_IEI_CELL_ID, 7, 8);
	decode_octets(&msg);
}

static void sweep_elements(void)
{
	static const uint16_t rrlp_lengths[] = { 0, 1, 2, 3, 127, 128, 255, 256, 257, 511, 512 };
	struct octets msg;

	/* Every identifier alone, and with its element, after and before the mandatory ones. */
	for (unsigned iei = 0; iei <= 0xff; iei++) {
		msg = message(BSSLAP_MSGT_RESET, ALL);
		ADD(&msg, iei);
		decode_octets(&msg);
		msg = message(BSSLAP_MSGT_RESET, ALL);
		if (!add_optional(&msg, iei))
			continue;
		decode_octets(&msg);
		msg = message(BSSLAP_MSGT_RESET, 0);
		CHECK(add_optional(&msg, iei));
		for (size_t i = 0; i < ARRAY_SIZE(elements); i++)
			add(&msg, elements[i].data, elements[i].len);
		decode_octets(&msg);
	}
	/* The elements whose format in C's table isn't the specification's. */
	for (unsigned octet = 0; octet <= 0xff; octet++) {
		msg = message(BSSLAP_MSGT_RESET, ALL);
		ADD(&msg, BSSLAP_IEI_LAC, octet, 0x17);
		decode_octets(&msg);
		msg = message(BSSLAP_MSGT_RESET, ALL);
		ADD(&msg, BSSLAP_IEI_TFI, octet);
		decode_octets(&msg);
		msg = message(BSSLAP_MSGT_RESET, ALL);
		ADD(&msg, BSSLAP_IEI_PWRUP_START_TIME, octet, 0x17);
		decode_octets(&msg);
	}
	for (size_t i = 0; i < ARRAY_SIZE(rrlp_lengths); i++) {
		const uint16_t len = rrlp_lengths[i];

		msg = message(BSSLAP_MSGT_RESET, ALL);
		ADD(&msg, BSSLAP_IEI_RRLP, len >> 8, len & 0xff);
		memset(msg.data + msg.len, 0x5a, len);
		msg.len += len;
		decode_octets(&msg);
	}
}

static void sweep_values(void)
{
	for (unsigned octet = 0; octet <= 0xff; octet++) {
		const uint8_t ta_response[] = { BSSLAP_MSGT_TA_RESPONSE, BSSLAP_IEI_CELL_ID,
			octet, octet ^ 0xff, BSSLAP_IEI_TA, octet };
		const uint8_t reject[] = { BSSLAP_MSGT_REJECT, BSSLAP_IEI_CAUSE, octet };
		const uint8_t abort[] = { BSSLAP_MSGT_ABORT, BSSLAP_IEI_CAUSE, octet };
		const uint8_t ta_layer3[] = { BSSLAP_MSGT_TA_LAYER3, BSSLAP_IEI_TA, octet };
		struct octets reset = message(BSSLAP_MSGT_RESET, ALL);

		decode(ta_response, sizeof(ta_response));
		decode(reject, sizeof(reject));
		decode(abort, sizeof(abort));
		decode(ta_layer3, sizeof(ta_layer3));
		reset.data[reset.len - 1] = octet;
		decode_octets(&reset);
		for (unsigned i = 0; i < 3; i++) {
			reset = message(BSSLAP_MSGT_RESET, ALL);
			reset.data[7 + i] = octet;
			decode_octets(&reset);
		}
	}
}

int main(void)
{
	printf("{\"schema\":\"bsslap-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	names();
	sweep_encode();
	sweep_layout();
	sweep_elements();
	sweep_values();
	return EXIT_SUCCESS;
}
