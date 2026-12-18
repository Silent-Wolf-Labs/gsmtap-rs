/*
 * Reference harness for the protocol part of libosmogsm's BSSMAP support (3GPP TS 48.008):
 * the element definition tables, the names, the Cause element and the Diagnostics
 * locations, and for the Global Call Reference of 3GPP TS 29.205.
 *
 * Calls the API directly and writes NDJSON: a metadata line, then one section per kind of
 * record. Text is in hex, so that no string holds a comma. The arguments are upstream's
 * gsm29205_test.ok and gsm0808_test.ok. Upstream's Global Call Reference tests and
 * test_dec_confusion() are replayed with the same calls, and the run fails unless their
 * output matches those files byte for byte.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#define _GNU_SOURCE
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <osmocom/core/msgb.h>
#include <osmocom/core/utils.h>
#include <osmocom/gsm/gsm0808.h>
#include <osmocom/gsm/gsm0808_utils.h>
#include <osmocom/gsm/gsm29205.h>
#include <osmocom/gsm/protocol/gsm_08_08.h>
#include <osmocom/gsm/tlv.h>

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define GUARD 0x55

enum section {
	DEFINITION, NAME, LOCATION, CAUSE_CLASS, CAUSE_ENCODE, CAUSE_GET, PARSE,
	GCR_ENCODE, GCR_DECODE, GCR_EQUAL, SECTION_COUNT
};

static const char *const kind_names[SECTION_COUNT] = {
	"definition", "name", "location", "cause_class", "cause_encode", "cause_get", "parse",
	"gcr_encode", "gcr_decode", "gcr_equal",
};

static FILE *sections[SECTION_COUNT];
static char *section_text[SECTION_COUNT];
static size_t section_size[SECTION_COUNT];
static const char *source = "sweep";

static void fail(const char *what)
{
	fprintf(stderr, "reference expectation failed: %s\n", what);
	exit(EXIT_FAILURE);
}

#define CHECK(condition) do { if (!(condition)) fail(#condition); } while (0)

static void hex_bytes(FILE *f, const char *key, const void *data, size_t length)
{
	fprintf(f, ",\"%s\":\"", key);
	for (size_t i = 0; i < length; i++)
		fprintf(f, "%02x", ((const unsigned char *)data)[i]);
	fprintf(f, "\"");
}

static FILE *start(enum section section)
{
	FILE *f = sections[section];

	fprintf(f, "{\"kind\":\"%s\",\"source\":\"%s\"", kind_names[section], source);
	return f;
}

/* ---- Definition tables ---- */

static void record_definition(const char *table, const struct tlv_definition *def)
{
	for (unsigned tag = 0; tag <= 0xff; tag++) {
		FILE *f = start(DEFINITION);

		fprintf(f, ",\"table\":\"%s\",\"tag\":%u,\"type\":%d,\"fixed_len\":%u}\n", table, tag,
			def->def[tag].type, def->def[tag].fixed_len);
	}
}

/* ---- Names ---- */

static const char *bssap_name(unsigned v) { return gsm0808_bssap_name(v); }
static const char *bssmap_name(unsigned v) { return gsm0808_bssmap_name(v); }
static const char *cause_name(unsigned v) { return gsm0808_cause_name(v); }
static const char *cause_class_name(unsigned v) { return gsm0808_cause_class_name(v); }
static const char *dlci_sapi_name(unsigned v) { return gsm0406_dlci_sapi_name(v); }
static const char *lcls_config_name(unsigned v) { return gsm0808_lcls_config_name(v); }
static const char *lcls_control_name(unsigned v) { return gsm0808_lcls_control_name(v); }
static const char *lcls_status_name(unsigned v) { return gsm0808_lcls_status_name(v); }
static const char *speech_codec_name(unsigned v) { return gsm0808_speech_codec_type_name(v); }
static const char *permitted_speech_name(unsigned v) { return gsm0808_permitted_speech_name(v); }
static const char *enc_alg_name(unsigned v) { return get_value_string(gsm0808_chosen_enc_alg_names, v); }

static const struct {
	const char *table;
	const char *(*name)(unsigned value);
} name_tables[] = {
	{ "bssap", bssap_name },
	{ "bssmap", bssmap_name },
	{ "cause", cause_name },
	{ "cause_class", cause_class_name },
	{ "dlci_sapi", dlci_sapi_name },
	{ "lcls_config", lcls_config_name },
	{ "lcls_control", lcls_control_name },
	{ "lcls_status", lcls_status_name },
	{ "speech_codec_type", speech_codec_name },
	{ "permitted_speech", permitted_speech_name },
	{ "chosen_enc_alg", enc_alg_name },
};

static void sweep_names(void)
{
	for (size_t i = 0; i < ARRAY_SIZE(name_tables); i++) {
		for (unsigned value = 0; value <= 0xff; value++) {
			const char *text = name_tables[i].name(value);
			FILE *f = start(NAME);

			fprintf(f, ",\"table\":\"%s\",\"value\":%u", name_tables[i].table, value);
			hex_bytes(f, "text", text, strlen(text));
			fprintf(f, "}\n");
		}
	}
}

static void sweep_locations(void)
{
	for (unsigned value = 0; value <= 0xff; value++) {
		const char *text = gsm0808_diagnostics_octet_location_str(value);
		FILE *f = start(LOCATION);

		fprintf(f, ",\"part\":\"octet\",\"value\":%u", value);
		hex_bytes(f, "text", text, strlen(text));
		fprintf(f, "}\n");
	}
	for (unsigned value = 0; value <= 0xff; value++) {
		const char *text = gsm0808_diagnostics_bit_location_str(value);
		FILE *f = start(LOCATION);

		fprintf(f, ",\"part\":\"bit\",\"value\":%u", value);
		hex_bytes(f, "text", text, strlen(text));
		fprintf(f, "}\n");
	}
}

/* ---- Cause ---- */

static void record_cause_encode(uint16_t cause)
{
	struct msgb *msg = msgb_alloc(64, "cause");
	uint8_t rc;
	FILE *f;

	CHECK(msg);
	rc = gsm0808_enc_cause(msg, cause);
	f = start(CAUSE_ENCODE);
	fprintf(f, ",\"cause\":%u,\"rc\":%u", cause, rc);
	hex_bytes(f, "out", msg->data, msg->len);
	fprintf(f, "}\n");
	msgb_free(msg);
}

static void record_cause_get(const uint8_t *value, size_t len, bool present)
{
	struct tlv_parsed tp = {};
	int rc;
	FILE *f;

	if (present) {
		tp.lv[GSM0808_IE_CAUSE].val = value;
		tp.lv[GSM0808_IE_CAUSE].len = len;
	}
	rc = (int)gsm0808_get_cause(&tp);
	f = start(CAUSE_GET);
	fprintf(f, ",\"present\":%d,\"rc\":%d", present, rc);
	hex_bytes(f, "value", value, present ? len : 0);
	fprintf(f, "}\n");
}

static void sweep_cause(void)
{
	static const uint8_t lows[] = { 0x00, 0x01, 0x20, 0x41, 0x7f, 0x80, 0xf0, 0xff };

	for (unsigned value = 0; value <= 0xff; value++) {
		FILE *f = start(CAUSE_CLASS);

		fprintf(f, ",\"cause\":%u,\"class\":%u,\"ext\":%d}\n", value, gsm0808_cause_class(value),
			gsm0808_cause_ext(value));
	}

	for (unsigned value = 0; value <= 0xff; value++)
		record_cause_encode(value);
	for (unsigned high = 1; high <= 0xff; high++)
		for (size_t i = 0; i < ARRAY_SIZE(lows); i++)
			record_cause_encode(high << 8 | lows[i]);

	record_cause_get(NULL, 0, false);
	record_cause_get((const uint8_t *)"", 0, true);
	for (unsigned value = 0; value <= 0xff; value++) {
		uint8_t bytes[3] = { value, 0x41, 0x20 };

		record_cause_get(bytes, 1, true);
		record_cause_get(bytes, 2, true);
		record_cause_get(bytes, 3, true);
	}
	for (size_t i = 0; i < ARRAY_SIZE(lows); i++) {
		uint8_t bytes[2] = { 0xa0, lows[i] };

		record_cause_get(bytes, 2, true);
	}
}

/* ---- Parsing with the tables ---- */

/* Parses with the table and records the result and each element it holds, as
 * tag:value pairs. */
static void record_parse(const char *table, const uint8_t *bytes, size_t len)
{
	const struct tlv_definition *def = strcmp(table, "bssmap") ?
		&gsm0808_old_bss_to_new_bss_info_att_tlvdef : gsm0808_att_tlvdef();
	struct tlv_parsed tp;
	const char *separator = "";
	FILE *f;
	int rc;

	rc = tlv_parse(&tp, def, bytes, len, 0, 0);
	f = start(PARSE);
	fprintf(f, ",\"table\":\"%s\"", table);
	hex_bytes(f, "input", bytes, len);
	fprintf(f, ",\"rc\":%d,\"elements\":\"", rc);
	for (unsigned tag = 0; tag <= 0xff; tag++) {
		if (!TLVP_PRESENT(&tp, tag))
			continue;
		fprintf(f, "%s%02x=", separator, tag);
		for (size_t i = 0; i < TLVP_LEN(&tp, tag); i++)
			fprintf(f, "%02x", TLVP_VAL(&tp, tag)[i]);
		separator = " ";
	}
	fprintf(f, "\"}\n");
}

/* The elements of a message from one of C's own builders. */
static void record_built(struct msgb *msg)
{
	CHECK(msg && msgb_length(msg) >= 3);
	CHECK(msg->data[0] == BSSAP_MSG_BSS_MANAGEMENT && msg->data[1] == msgb_length(msg) - 2);
	record_parse("bssmap", msg->data + 3, msgb_length(msg) - 3);
	msgb_free(msg);
}

static void sweep_parse(void)
{
	const struct gsm0808_channel_type ct = {
		.ch_indctr = GSM0808_CHAN_SPEECH,
		.ch_rate_type = GSM0808_SPEECH_FULL_PREF,
		.perm_spch = { GSM0808_PERM_FR2 },
		.perm_spch_len = 1,
	};
	struct osmo_lcls lcls = {
		.config = GSM0808_LCLS_CFG_BOTH_WAY,
		.control = GSM0808_LCLS_CSC_CONNECT,
		.gcr = {
			.net_len = 3,
			.net = { 0x51, 0x52, 0x53 },
			.node = 0xdead,
			.cr = { 0x41, 0x42, 0x43, 0x44, 0x45 },
		},
		.gcr_available = true,
	};
	/* Resource Indication Method, Resource Available, Cell Identifier (a CI) and Total
	 * Resource Accessible. */
	static const uint8_t resource_indication[] = {
		0x1c, 0x01,
		0x03, 0, 1, 0, 2, 0, 3, 0, 4, 0, 5, 0, 6, 0, 7, 0, 8, 0, 9, 0, 10,
		0x05, 0x03, 0x02, 0x12, 0x34,
		0x22, 0x00, 0x10, 0x00, 0x20,
	};
	/* Trace Type, Triggerid, Trace Reference, Transactionid. */
	static const uint8_t msc_invoke_trace[] = {
		0x25, 0x01, 0x26, 0x03, 0x61, 0x62, 0x63, 0x27, 0x12, 0x34, 0x28, 0x02, 0x00, 0x05,
	};
	/* Circuit Identity Code, Cause, Connection Release Requested. */
	static const uint8_t block[] = { 0x01, 0x00, 0x21, 0x04, 0x01, 0x07, 0x36 };
	/* Extra Information, an unassigned field element, PS Indication. */
	static const uint8_t unknown_field_element[] = {
		0x01, 0x01, 0x05, 0x40, 0x02, 0xaa, 0xbb, 0x0d, 0x01, 0x00,
	};
	/* Extra Information, Last used E-UTRAN PLMN ID, PS Indication. */
	static const uint8_t known_field_elements[] = {
		0x01, 0x01, 0x05, 0x95, 0x00, 0xf1, 0x10, 0x0d, 0x01, 0x00,
	};
	uint8_t bytes[32];

	/* Each tag alone, then with a value of 24 bytes that reads as elements itself. */
	for (unsigned tag = 0; tag <= 0xff; tag++) {
		bytes[0] = tag;
		record_parse("bssmap", bytes, 1);
		record_parse("field_elements", bytes, 1);
		for (size_t i = 1; i <= 24; i++)
			bytes[i] = 0x1b;
		bytes[1] = 2;
		record_parse("bssmap", bytes, 25);
		for (size_t i = 1; i <= 24; i += 2) {
			bytes[i] = 0x01;
			bytes[i + 1] = 0x00;
		}
		record_parse("field_elements", bytes, 25);
	}

	/* Messages laid out as TS 48.008 3.2.1 has them, without the message type. */
	source = "spec";
	record_parse("bssmap", resource_indication, sizeof(resource_indication));
	record_parse("bssmap", msc_invoke_trace, sizeof(msc_invoke_trace));
	record_parse("bssmap", block, sizeof(block));
	record_parse("field_elements", unknown_field_element, sizeof(unknown_field_element));
	record_parse("field_elements", known_field_elements, sizeof(known_field_elements));

	source = "builder";
	record_built(gsm0808_create_lcls_notification(GSM0808_LCLS_STS_NO_LONGER_LS, false));
	record_built(gsm0808_create_lcls_notification(GSM0808_LCLS_STS_NO_LONGER_LS, true));
	lcls.corr_needed = true;
	record_built(gsm0808_create_ass2(&ct, NULL, NULL, NULL, NULL, NULL, &lcls));
	lcls.corr_needed = false;
	record_built(gsm0808_create_ass2(&ct, NULL, NULL, NULL, NULL, NULL, &lcls));
	record_built(gsm0808_create_clear_command2(GSM0808_CAUSE_CALL_CONTROL, true));
	source = "sweep";
}

/* ---- Global Call Reference ---- */

static void gcr_fields(FILE *f, const char *prefix, const struct osmo_gcr_parsed *g)
{
	char key[16];

	fprintf(f, ",\"%snet_len\":%u", prefix, g->net_len);
	snprintf(key, sizeof(key), "%snet", prefix);
	hex_bytes(f, key, g->net, sizeof(g->net));
	fprintf(f, ",\"%snode\":%u", prefix, g->node);
	snprintf(key, sizeof(key), "%scr", prefix);
	hex_bytes(f, key, g->cr, sizeof(g->cr));
}

static void record_gcr_encode(const struct osmo_gcr_parsed *g)
{
	struct msgb *msg = msgb_alloc(64, "gcr");
	uint8_t rc;
	FILE *f;

	CHECK(msg);
	rc = osmo_enc_gcr(msg, g);
	f = start(GCR_ENCODE);
	gcr_fields(f, "", g);
	fprintf(f, ",\"rc\":%u", rc);
	hex_bytes(f, "out", msg->data, msg->len);
	fprintf(f, "}\n");
	msgb_free(msg);
}

static void record_gcr_decode(const uint8_t *bytes, size_t len)
{
	struct osmo_gcr_parsed g;
	int rc;
	FILE *f;

	memset(&g, GUARD, sizeof(g));
	rc = osmo_dec_gcr(&g, bytes, len);
	f = start(GCR_DECODE);
	hex_bytes(f, "input", bytes, len);
	fprintf(f, ",\"rc\":%d", rc);
	gcr_fields(f, "", &g);
	fprintf(f, "}\n");
}

static void record_gcr_equal(const struct osmo_gcr_parsed *a, const struct osmo_gcr_parsed *b)
{
	FILE *f = start(GCR_EQUAL);

	gcr_fields(f, "a_", a);
	gcr_fields(f, "b_", b);
	fprintf(f, ",\"equal\":%d}\n", osmo_gcr_eq(a, b));
}

static void sweep_gcr(void)
{
	const struct osmo_gcr_parsed base = {
		.net_len = 4,
		.net = { 0x51, 0x52, 0x53, 0x54, 0x55 },
		.node = 0xdead,
		.cr = { 0x41, 0x42, 0x43, 0x44, 0x45 },
	};
	struct osmo_gcr_parsed other;
	uint8_t bytes[20];
	struct msgb *msg;

	for (unsigned net_len = 0; net_len <= 8; net_len++) {
		other = base;
		other.net_len = net_len;
		record_gcr_encode(&other);
	}
	other = base;
	other.net_len = 255;
	record_gcr_encode(&other);

	for (unsigned net_len = 3; net_len <= 5; net_len++) {
		size_t full;

		other = base;
		other.net_len = net_len;
		msg = msgb_alloc(64, "gcr");
		CHECK(msg);
		full = osmo_enc_gcr(msg, &other);
		CHECK(full == 10 + net_len && full == msgb_length(msg));
		memset(bytes, 0xee, sizeof(bytes));
		memcpy(bytes, msg->data, full);
		msgb_free(msg);

		/* Every length up to past the end. */
		for (size_t len = 0; len <= full + 2; len++)
			record_gcr_decode(bytes, len);
		/* Every value of each length byte, with all the bytes. */
		for (unsigned value = 0; value <= 0xff; value++) {
			size_t at[] = { 0, 1 + net_len, 4 + net_len };

			for (size_t i = 0; i < ARRAY_SIZE(at); i++) {
				uint8_t saved = bytes[at[i]];

				bytes[at[i]] = value;
				record_gcr_decode(bytes, full);
				bytes[at[i]] = saved;
			}
		}
	}

	record_gcr_equal(&base, &base);
	for (unsigned net_len = 3; net_len <= 5; net_len++) {
		other = base;
		other.net_len = net_len;
		record_gcr_equal(&base, &other);
	}
	for (size_t i = 0; i < 5; i++) {
		other = base;
		other.net[i] ^= 1;
		record_gcr_equal(&base, &other);
		other = base;
		other.cr[i] ^= 1;
		record_gcr_equal(&base, &other);
	}
	other = base;
	other.node ^= 0x0100;
	record_gcr_equal(&base, &other);
}

/* ---- Upstream's tests, replayed ---- */

static void replay_gcr(FILE *out)
{
	static const uint8_t res[] = {
		0x03, 0x51, 0x52, 0x53, 0x02, 0xde, 0xad, 0x05, 0x41, 0x42, 0x43, 0x44, 0x45
	};
	static const uint8_t longest[] = {
		0x05, 0x51, 0x52, 0x53, 0x54, 0x55, 0x02, 0xde, 0xad, 0x05, 0x41, 0x42, 0x43, 0x44, 0x45
	};
	const struct osmo_gcr_parsed g = {
		.net_len = 3,
		.net = { 0x51, 0x52, 0x53 },
		.node = 0xDEAD,
		.cr = { 0x41, 0x42, 0x43, 0x44, 0x45 }
	};
	struct osmo_gcr_parsed p = {};
	struct msgb *msg;
	uint8_t len;
	int rc;

	fprintf(out, "Testing 3GPP TS 29.205 routines...\n");
	msg = msgb_alloc_headroom(BSSMAP_MSG_SIZE, BSSMAP_MSG_HEADROOM, "global call reference");
	CHECK(msg);
	len = osmo_enc_gcr(msg, &g);
	record_gcr_encode(&g);
	fprintf(out, "Testing Global Call Reference encoder...\n\t%d bytes added: %s\n", len,
		len == ARRAY_SIZE(res) ? "OK" : "FAIL");
	CHECK(msgb_length(msg) == sizeof(res) && !memcmp(msg->data, res, sizeof(res)));
	rc = osmo_dec_gcr(&p, msgb_data(msg), msgb_length(msg));
	record_gcr_decode(msgb_data(msg), msgb_length(msg));
	CHECK(rc >= 0 && osmo_gcr_eq(&p, &g));
	record_gcr_equal(&p, &g);
	fprintf(out, "\tdecoded %d bytes: %s\n", rc, rc == len ? "OK" : "FAIL");
	msgb_free(msg);

	fprintf(out, "Testing Global Call Reference decoder against short buffers...\n");
	for (len = 13; len <= ARRAY_SIZE(longest); len++) {
		rc = osmo_dec_gcr(&p, longest, len);
		record_gcr_decode(longest, len);
		fprintf(out, "\tosmo_dec_gcr(len=%u) -> %s\n", len, rc == len ? "OK" : "FAIL");
	}
	fprintf(out, "Done.\n");
}

static void replay_confusion(FILE *out)
{
	static const uint8_t hex[] =
		{ 0x26, 0x04, 0x01, 0x52, 0x1f, 0x07, 0x00, 0xff, 0x00, 0x03, 0x25, 0x03, 0x25 };
	const struct gsm0808_diagnostics *diag;
	enum gsm0808_cause_class cause_class;
	enum gsm0808_cause cause;
	struct tlv_parsed tp;
	int diag_len;

	fprintf(out, "Testing decoding CONFUSION\n");
	record_parse("bssmap", hex + 1, sizeof(hex) - 1);
	tlv_parse(&tp, gsm0808_att_tlvdef(), hex + 1, sizeof(hex) - 1, 0, 0);
	CHECK(TLVP_PRESENT(&tp, GSM0808_IE_CAUSE) && TLVP_PRESENT(&tp, GSM0808_IE_DIAGNOSTIC));
	diag_len = TLVP_LEN(&tp, GSM0808_IE_DIAGNOSTIC);
	CHECK(diag_len >= 5);
	cause = gsm0808_get_cause(&tp);
	record_cause_get(TLVP_VAL(&tp, GSM0808_IE_CAUSE), TLVP_LEN(&tp, GSM0808_IE_CAUSE), true);
	CHECK((int)cause >= 0);
	cause_class = gsm0808_cause_class(cause);
	fprintf(out, "  Cause class %d/0x%x (%s)\n", cause_class, cause_class,
		gsm0808_cause_class_name(cause_class));
	fprintf(out, "  Cause %d/0x%x (%s)\n", cause, cause, gsm0808_cause_name(cause));
	diag = (const struct gsm0808_diagnostics *)TLVP_VAL(&tp, GSM0808_IE_DIAGNOSTIC);
	fprintf(out, "  Diagnostics error octet location %d (%s)\n", diag->error_pointer_octet,
		gsm0808_diagnostics_octet_location_str(diag->error_pointer_octet));
	fprintf(out, "  Diagnostics error bit location %d (%s)\n", diag->error_pointer_bit,
		gsm0808_diagnostics_bit_location_str(diag->error_pointer_bit));
	fprintf(out, "  Diagnostics message that provoked the error: %s\n",
		osmo_hexdump(diag->msg, diag_len - 2));
}

static char *read_file(const char *path)
{
	FILE *file = fopen(path, "r");
	char *text;
	size_t size;

	CHECK(file);
	CHECK(fseek(file, 0, SEEK_END) == 0);
	size = ftell(file);
	CHECK(fseek(file, 0, SEEK_SET) == 0);
	text = calloc(1, size + 1);
	CHECK(text && fread(text, 1, size, file) == size);
	fclose(file);
	return text;
}

/* Runs the replay and fails unless its output is `whole ? all : part` of the .ok file. */
static void check_replay(void (*replay)(FILE *), const char *ok_path, bool whole)
{
	char *ok = read_file(ok_path), *text;
	const char *found;
	size_t size;
	FILE *out = open_memstream(&text, &size);

	CHECK(out);
	source = "upstream";
	replay(out);
	source = "sweep";
	fclose(out);
	found = strstr(ok, text);
	if (!found || (whole ? strcmp(ok, text) != 0 : found != ok && found[-1] != '\n')) {
		fwrite(text, 1, size, stderr);
		fail("replayed output differs from upstream's");
	}
	free(text);
	free(ok);
}

int main(int argc, char **argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: %s gsm29205_test.ok gsm0808_test.ok\n", argv[0]);
		return EXIT_FAILURE;
	}
	for (size_t i = 0; i < SECTION_COUNT; i++) {
		sections[i] = open_memstream(&section_text[i], &section_size[i]);
		CHECK(sections[i]);
	}

	check_replay(replay_gcr, argv[1], true);
	check_replay(replay_confusion, argv[2], false);
	source = "upstream";
	record_cause_encode(0x41);
	record_cause_encode(0x8041);
	source = "sweep";
	record_definition("bssmap", gsm0808_att_tlvdef());
	record_definition("field_elements", &gsm0808_old_bss_to_new_bss_info_att_tlvdef);
	sweep_names();
	sweep_locations();
	sweep_cause();
	sweep_parse();
	sweep_gcr();

	printf("{\"schema\":\"gsm0808_protocol-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	for (size_t i = 0; i < SECTION_COUNT; i++) {
		fclose(sections[i]);
		fwrite(section_text[i], 1, section_size[i], stdout);
		free(section_text[i]);
	}
	return EXIT_SUCCESS;
}
