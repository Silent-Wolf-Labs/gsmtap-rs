/*
 * Reference harness for libosmogsm's Cell Identifier, Cell Identifier List and Cell
 * Identifier List Segment functions (3GPP TS 48.008 3.2.2.17, 3.2.2.27 and 3.2.2.27a to f).
 *
 * Calls the API directly and writes NDJSON: a metadata line, then one section per kind of
 * record. Names are in hex. A cell is its values in decimal with a dot between them, MCC,
 * MNC and the three-digit flag first, or "-" for a kind without values; a list has spaces
 * between its cells. The argument is upstream's gsm0808_test.ok. Upstream's gsm0808_test.c
 * is included whole, so its own cell identifier tests run here, and the run fails unless
 * their output matches that file byte for byte.
 *
 * Kinds that C can't encode abort in OSMO_ASSERT(), so they are only decoded, matched,
 * converted and named.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#define _GNU_SOURCE
/* From the checkout's tests, for its static test functions and tables. */
#define main upstream_main
#include <gsm0808_test.c>
#undef main

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <osmocom/core/msgb.h>
#include <osmocom/core/utils.h>

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define GUARD 0x55
#define MAXLEN GSM0808_CELL_ID_LIST2_MAXLEN

enum section {
	DISCR_NAME, ITEM_DECODE, ITEM_ENCODE, LIST_ENCODE, LIST_DECODE, LIST_ADD, TO_LIST,
	CELL_ENCODE, CELL_DECODE, SEGMENT_ENCODE, SEGMENT_DECODE, MATCH, LIST_MATCH, TO_CGI,
	FROM_CGI, CELL_NAME, LIST_NAME, SECTION_COUNT
};

static const char *const kind_names[SECTION_COUNT] = {
	"discr_name", "item_decode", "item_encode", "list_encode", "list_decode", "list_add",
	"to_list", "cell_encode", "cell_decode", "segment_encode", "segment_decode", "match",
	"list_match", "to_cgi", "from_cgi", "cell_name", "list_name",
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

static bool untouched(const void *data, size_t length)
{
	for (size_t i = 0; i < length; i++)
		if (((const unsigned char *)data)[i] != GUARD)
			return false;
	return true;
}

/* ---- Cells as text ---- */

static void lai_text(FILE *f, const struct osmo_location_area_id *lai)
{
	fprintf(f, "%u.%u.%d.%u", lai->plmn.mcc, lai->plmn.mnc, lai->plmn.mnc_3_digits, lai->lac);
}

static void cell_text(FILE *f, unsigned discr, const union gsm0808_cell_id_u *u)
{
	switch (discr) {
	case CELL_IDENT_WHOLE_GLOBAL:
		lai_text(f, &u->global.lai);
		fprintf(f, ".%u", u->global.cell_identity);
		break;
	case CELL_IDENT_LAC_AND_CI:
		fprintf(f, "%u.%u", u->lac_and_ci.lac, u->lac_and_ci.ci);
		break;
	case CELL_IDENT_CI:
		fprintf(f, "%u", u->ci);
		break;
	case CELL_IDENT_LAI:
		lai_text(f, &u->lai_and_lac);
		break;
	case CELL_IDENT_LAC:
		fprintf(f, "%u", u->lac);
		break;
	case CELL_IDENT_SAI:
		lai_text(f, &u->sai.lai);
		fprintf(f, ".%u", u->sai.sac);
		break;
	case CELL_IDENT_WHOLE_GLOBAL_PS:
		lai_text(f, &u->global_ps.rai.lac);
		fprintf(f, ".%u.%u", u->global_ps.rai.rac, u->global_ps.cell_identity);
		break;
	default:
		fprintf(f, "-");
		break;
	}
}

static void cells(FILE *f, const char *prefix, unsigned discr, const union gsm0808_cell_id_u *u,
		  unsigned count)
{
	fprintf(f, ",\"%sdiscr\":%u,\"%scells\":\"", prefix, discr, prefix);
	for (unsigned i = 0; i < count; i++) {
		if (i)
			fprintf(f, " ");
		cell_text(f, discr, &u[i]);
	}
	fprintf(f, "\"");
}

static void list_fields(FILE *f, const char *prefix, const struct gsm0808_cell_id_list2 *cil)
{
	cells(f, prefix, cil->id_discr, cil->id_list, cil->id_list_len);
}

static void cell_fields(FILE *f, const char *prefix, const struct gsm0808_cell_id *cid)
{
	cells(f, prefix, cid->id_discr, &cid->id, 1);
}

/* ---- Samples ---- */

/* The kinds C encodes. */
static const unsigned kinds[] = {
	CELL_IDENT_WHOLE_GLOBAL, CELL_IDENT_LAC_AND_CI, CELL_IDENT_CI, CELL_IDENT_NO_CELL,
	CELL_IDENT_LAI, CELL_IDENT_LAC, CELL_IDENT_BSS, CELL_IDENT_SAI, CELL_IDENT_WHOLE_GLOBAL_PS,
};

#define PLMN(MCC, MNC, THREE) { .mcc = MCC, .mnc = MNC, .mnc_3_digits = THREE }
#define LAI(THREE, LAC) { .plmn = PLMN(262, 42, THREE), .lac = LAC }

static const struct gsm0808_cell_id samples[] = {
	{ CELL_IDENT_WHOLE_GLOBAL, { .global = { LAI(false, 0x1234), 5 } } },
	{ CELL_IDENT_WHOLE_GLOBAL, { .global = { LAI(false, 0x1234), 6 } } },
	{ CELL_IDENT_WHOLE_GLOBAL, { .global = { LAI(false, 0x4321), 5 } } },
	{ CELL_IDENT_WHOLE_GLOBAL, { .global = { LAI(true, 0x1234), 5 } } },
	{ CELL_IDENT_LAC_AND_CI, { .lac_and_ci = { 0x1234, 5 } } },
	{ CELL_IDENT_LAC_AND_CI, { .lac_and_ci = { 0x1234, 6 } } },
	{ CELL_IDENT_LAC_AND_CI, { .lac_and_ci = { 0x4321, 5 } } },
	{ CELL_IDENT_CI, { .ci = 5 } },
	{ CELL_IDENT_CI, { .ci = 6 } },
	{ CELL_IDENT_NO_CELL, {} },
	{ CELL_IDENT_LAI, { .lai_and_lac = LAI(false, 0x1234) } },
	{ CELL_IDENT_LAI, { .lai_and_lac = LAI(false, 0x4321) } },
	{ CELL_IDENT_LAI, { .lai_and_lac = LAI(true, 0x1234) } },
	{ CELL_IDENT_LAC, { .lac = 0x1234 } },
	{ CELL_IDENT_LAC, { .lac = 0x4321 } },
	{ CELL_IDENT_BSS, {} },
	{ CELL_IDENT_UTRAN_PLMN_LAC_RNC, {} },
	{ CELL_IDENT_UTRAN_RNC, {} },
	{ CELL_IDENT_UTRAN_LAC_RNC, {} },
	{ CELL_IDENT_SAI, { .sai = { LAI(false, 0x1234), 5 } } },
	{ CELL_IDENT_SAI, { .sai = { LAI(false, 0x1234), 6 } } },
	{ CELL_IDENT_SAI, { .sai = { LAI(false, 0x4321), 5 } } },
	{ CELL_IDENT_WHOLE_GLOBAL_PS, { .global_ps = { { LAI(false, 0x1234), 7 }, 5 } } },
	{ CELL_IDENT_WHOLE_GLOBAL_PS, { .global_ps = { { LAI(false, 0x1234), 8 }, 5 } } },
	{ CELL_IDENT_WHOLE_GLOBAL_PS, { .global_ps = { { LAI(false, 0x1234), 7 }, 6 } } },
};

static bool encodable(unsigned discr)
{
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++)
		if (kinds[i] == discr)
			return true;
	return false;
}

/* The n-th of a kind's cells, all different. */
static union gsm0808_cell_id_u nth(unsigned discr, unsigned n)
{
	const struct osmo_location_area_id lai = {
		.plmn = PLMN(n % 2 ? 310 : 1, n % 2 ? 410 : 1, n % 2),
		.lac = 0x1200 + n,
	};
	union gsm0808_cell_id_u u = {};

	switch (discr) {
	case CELL_IDENT_WHOLE_GLOBAL:
		u.global = (struct osmo_cell_global_id){ lai, 0xff00 + n };
		break;
	case CELL_IDENT_LAC_AND_CI:
		u.lac_and_ci = (struct osmo_lac_and_ci_id){ lai.lac, 0xff00 + n };
		break;
	case CELL_IDENT_CI:
		u.ci = 0xff00 + n;
		break;
	case CELL_IDENT_LAI:
		u.lai_and_lac = lai;
		break;
	case CELL_IDENT_LAC:
		u.lac = lai.lac;
		break;
	case CELL_IDENT_SAI:
		u.sai = (struct osmo_service_area_id){ lai, 0xff00 + n };
		break;
	case CELL_IDENT_WHOLE_GLOBAL_PS:
		u.global_ps = (struct osmo_cell_global_id_ps){ { lai, n }, 0xff00 + n };
		break;
	}
	return u;
}

/* The kind's cells from the first-th on. */
static struct gsm0808_cell_id_list2 make_list(unsigned discr, unsigned first, unsigned count)
{
	struct gsm0808_cell_id_list2 cil = { .id_discr = discr, .id_list_len = count };

	CHECK(count <= MAXLEN);
	for (unsigned i = 0; i < count; i++)
		cil.id_list[i] = nth(discr, first + i);
	return cil;
}

static bool has_values(unsigned discr)
{
	return discr != CELL_IDENT_NO_CELL && discr != CELL_IDENT_BSS;
}

/* Octets whose nibbles are all decimal digits, so that any PLMN read from them is valid. */
static void digits(uint8_t *bytes, size_t len)
{
	static const uint8_t pattern[] = { 0x12, 0x34, 0x56, 0x78, 0x90, 0x23, 0x45, 0x67, 0x89, 0x01, 0x37 };

	for (size_t i = 0; i < len; i++)
		bytes[i] = pattern[i % sizeof(pattern)];
}

/* ---- One cell's value ---- */

static void record_item_decode(unsigned discr, const uint8_t *bytes, size_t len)
{
	union gsm0808_cell_id_u u;
	int rc;
	FILE *f;

	memset(&u, GUARD, sizeof(u));
	rc = gsm0808_decode_cell_id_u(&u, discr, bytes, len);
	if (rc)
		CHECK(untouched(&u, sizeof(u)));
	f = start(ITEM_DECODE);
	hex_bytes(f, "input", bytes, len);
	fprintf(f, ",\"rc\":%d", rc);
	cells(f, "", discr, &u, rc ? 0 : 1);
	fprintf(f, "}\n");
}

static void sweep_items(void)
{
	static const unsigned discrs[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 127, 128, 129, 255 };
	static const uint8_t two_digit_mnc[] = { 0x62, 0xf2, 0x24, 0x12, 0x34, 0x00, 0x05, 0x07 };
	static const uint8_t hex_plmn[] = { 0xaa, 0xaa, 0xaa, 0x12, 0x34, 0x00, 0x05, 0x07 };
	uint8_t bytes[10];

	digits(bytes, sizeof(bytes));
	for (size_t i = 0; i < ARRAY_SIZE(discrs); i++) {
		for (size_t len = 0; len <= sizeof(bytes); len++)
			record_item_decode(discrs[i], bytes, len);
		record_item_decode(discrs[i], two_digit_mnc, sizeof(two_digit_mnc));
		record_item_decode(discrs[i], hex_plmn, sizeof(hex_plmn));
	}

	for (size_t i = 0; i < ARRAY_SIZE(samples); i++) {
		struct msgb *msg = msgb_alloc(64, "item");
		FILE *f;

		CHECK(msg);
		if (encodable(samples[i].id_discr)) {
			gsm0808_msgb_put_cell_id_u(msg, samples[i].id_discr, &samples[i].id);
			f = start(ITEM_ENCODE);
			cell_fields(f, "", &samples[i]);
			hex_bytes(f, "out", msg->data, msg->len);
			fprintf(f, "}\n");
		}
		msgb_free(msg);
	}
}

/* ---- Lists ---- */

static void record_list_encode(const struct gsm0808_cell_id_list2 *cil)
{
	struct msgb *msg = msgb_alloc(1200, "list");
	uint8_t rc;
	FILE *f;

	CHECK(msg);
	rc = gsm0808_enc_cell_id_list2(msg, cil);
	f = start(LIST_ENCODE);
	list_fields(f, "", cil);
	fprintf(f, ",\"rc\":%u", rc);
	hex_bytes(f, "out", msg->data, msg->len);
	fprintf(f, "}\n");
	msgb_free(msg);
}

/* C clears the list before it reads the cells, but not for an empty input. The record has
 * the kind and length it left, and the cells it decoded. */
static void record_list_decode(const uint8_t *bytes, size_t len)
{
	struct gsm0808_cell_id_list2 cil;
	bool kept;
	int rc;
	FILE *f;

	memset(&cil, GUARD, sizeof(cil));
	rc = gsm0808_dec_cell_id_list2(&cil, bytes, len);
	kept = untouched(&cil, sizeof(cil));
	if (rc < 0 && !kept)
		CHECK(cil.id_discr == 0 && cil.id_list_len == 0);
	CHECK(rc >= 0 || kept == (len == 0));
	f = start(LIST_DECODE);
	hex_bytes(f, "input", bytes, len);
	fprintf(f, ",\"rc\":%d,\"kept\":%d", rc, kept);
	cells(f, "", rc < 0 ? 0 : cil.id_discr, cil.id_list, rc < 0 ? 0 : cil.id_list_len);
	fprintf(f, "}\n");
}

static void record_list_add(const struct gsm0808_cell_id_list2 *dst, const struct gsm0808_cell_id_list2 *src)
{
	struct gsm0808_cell_id_list2 result = *dst;
	int rc = gsm0808_cell_id_list_add(&result, src);
	FILE *f = start(LIST_ADD);

	list_fields(f, "dst_", dst);
	list_fields(f, "src_", src);
	fprintf(f, ",\"rc\":%d", rc);
	list_fields(f, "", &result);
	fprintf(f, "}\n");
}

static void sweep_lists(void)
{
	struct gsm0808_cell_id_list2 dst, src;
	uint8_t bytes[255];

	for (size_t k = 0; k < ARRAY_SIZE(kinds); k++) {
		/* Octets of one cell in a BSSMAP element. */
		static const unsigned sizes[] = { 7, 4, 2, 0, 5, 2, 0, 7, 7 };
		unsigned limit = sizes[k] ? 254 / sizes[k] : 0;

		for (unsigned count = 0; count <= 3; count++) {
			src = make_list(kinds[k], 0, count);
			record_list_encode(&src);
		}
		if (!sizes[k])
			continue;
		/* The most cells a length octet can count, one more, and the most C holds. */
		src = make_list(kinds[k], 0, limit);
		record_list_encode(&src);
		if (limit < MAXLEN) {
			src = make_list(kinds[k], 0, limit + 1);
			record_list_encode(&src);
			src = make_list(kinds[k], 0, MAXLEN);
			record_list_encode(&src);
		}
	}

	digits(bytes + 1, sizeof(bytes) - 1);
	for (unsigned first = 0; first <= 0xff; first++) {
		bytes[0] = first;
		record_list_decode(bytes, 15);
	}
	for (unsigned discr = 0; discr <= 0x0f; discr++) {
		bytes[0] = discr;
		for (size_t len = 0; len <= 23; len++)
			record_list_decode(bytes, len);
		for (size_t len = 253; len <= 255; len++)
			record_list_decode(bytes, len);
	}

	/* Every two kinds: a list of two, and the same empty, with one known and two new cells,
	 * one of them twice. */
	for (size_t a = 0; a < ARRAY_SIZE(kinds); a++) {
		for (size_t b = 0; b < ARRAY_SIZE(kinds); b++) {
			dst = make_list(kinds[a], 0, has_values(kinds[a]) ? 2 : 0);
			src = make_list(kinds[b], 1, has_values(kinds[b]) ? 4 : 0);
			src.id_list[3] = src.id_list[1];
			record_list_add(&dst, &src);
			dst.id_list_len = 0;
			record_list_add(&dst, &src);
		}
	}
	/* Cells of the samples that differ in one value. */
	for (size_t a = 0; a < ARRAY_SIZE(samples); a++) {
		for (size_t b = 0; b < ARRAY_SIZE(samples); b++) {
			if (samples[a].id_discr != samples[b].id_discr || !encodable(samples[a].id_discr))
				continue;
			gsm0808_cell_id_to_list(&dst, &samples[a]);
			gsm0808_cell_id_to_list(&src, &samples[b]);
			record_list_add(&dst, &src);
		}
	}
	/* Up to the list's end and past it. */
	dst = make_list(CELL_IDENT_LAC, 0, MAXLEN - 2);
	for (unsigned count = 1; count <= 4; count++) {
		src = make_list(CELL_IDENT_LAC, MAXLEN - 3, count);
		record_list_add(&dst, &src);
	}
	dst = make_list(CELL_IDENT_LAC, 0, MAXLEN);
	src = make_list(CELL_IDENT_LAC, 3, 2);
	record_list_add(&dst, &src);

	for (size_t i = 0; i <= ARRAY_SIZE(samples); i++) {
		const struct gsm0808_cell_id *cid = i < ARRAY_SIZE(samples) ? &samples[i] : NULL;
		FILE *f;

		memset(&dst, GUARD, sizeof(dst));
		gsm0808_cell_id_to_list(&dst, cid);
		f = start(TO_LIST);
		fprintf(f, ",\"present\":%d", cid != NULL);
		cells(f, "src_", cid ? cid->id_discr : 0, cid ? &cid->id : NULL, cid ? 1 : 0);
		list_fields(f, "", &dst);
		fprintf(f, "}\n");
	}
}

/* ---- Single cells ---- */

static void record_cell_decode(const uint8_t *bytes, size_t len)
{
	struct gsm0808_cell_id cid;
	int rc;
	FILE *f;

	memset(&cid, GUARD, sizeof(cid));
	rc = gsm0808_dec_cell_id(&cid, bytes, len);
	if (rc < 0)
		CHECK(untouched(&cid, sizeof(cid)));
	f = start(CELL_DECODE);
	hex_bytes(f, "input", bytes, len);
	fprintf(f, ",\"rc\":%d", rc);
	cells(f, "", rc < 0 ? 0 : cid.id_discr, &cid.id, rc < 0 ? 0 : 1);
	fprintf(f, "}\n");
}

static void sweep_cells(void)
{
	uint8_t bytes[18];

	for (size_t i = 0; i < ARRAY_SIZE(samples); i++) {
		struct msgb *msg;
		uint8_t rc;
		FILE *f;

		if (!encodable(samples[i].id_discr))
			continue;
		msg = msgb_alloc(64, "cell");
		CHECK(msg);
		rc = gsm0808_enc_cell_id(msg, &samples[i]);
		f = start(CELL_ENCODE);
		cell_fields(f, "", &samples[i]);
		fprintf(f, ",\"rc\":%u", rc);
		hex_bytes(f, "out", msg->data, msg->len);
		fprintf(f, "}\n");
		msgb_free(msg);
	}

	digits(bytes + 1, sizeof(bytes) - 1);
	for (unsigned first = 0; first <= 0xff; first++) {
		bytes[0] = first;
		record_cell_decode(bytes, 8);
	}
	for (unsigned discr = 0; discr <= 0x0f; discr++) {
		bytes[0] = discr;
		for (size_t len = 0; len <= sizeof(bytes); len++)
			record_cell_decode(bytes, len);
	}
}

/* ---- List segments ---- */

static void record_segment_decode(const uint8_t *bytes, size_t len)
{
	struct gsm0808_cell_id_list_segment segment;
	int rc;
	FILE *f;

	memset(&segment, GUARD, sizeof(segment));
	rc = gsm0808_dec_cell_id_list_segment(&segment, bytes, len);
	f = start(SEGMENT_DECODE);
	hex_bytes(f, "input", bytes, len);
	fprintf(f, ",\"rc\":%d,\"last\":%u,\"number\":%u", rc, segment.seq_last, segment.seq_number);
	cells(f, "", rc < 0 ? 0 : segment.cil.id_discr, segment.cil.id_list, rc < 0 ? 0 : segment.cil.id_list_len);
	fprintf(f, "}\n");
}

static void record_segment_encode(uint8_t ie_type, const struct gsm0808_cell_id_list_segment *segment)
{
	struct msgb *msg = msgb_alloc(1200, "segment");
	uint8_t rc;
	FILE *f;

	CHECK(msg);
	rc = gsm0808_enc_cell_id_list_segment(msg, ie_type, segment);
	f = start(SEGMENT_ENCODE);
	fprintf(f, ",\"ie_type\":%u,\"last\":%u,\"number\":%u", ie_type, segment->seq_last, segment->seq_number);
	list_fields(f, "", &segment->cil);
	fprintf(f, ",\"rc\":%u", rc);
	hex_bytes(f, "out", msg->data, msg->len);
	fprintf(f, "}\n");
	/* C's own encoding, as its decoder takes it. */
	if (ie_type == GSM0808_IE_CELL_ID_LIST_SEGMENT && msg->len >= 3 && msg->len <= 257 &&
	    msg->data[1] == msg->len - 2) {
		const char *saved = source;

		source = "encoder";
		record_segment_decode(msg->data + 2, msg->len - 2);
		source = saved;
	}
	msgb_free(msg);
}

static void sweep_segments(void)
{
	static const uint8_t ie_types[] = {
		GSM0808_IE_CELL_ID_LIST_SEGMENT, GSM0808_IE_CELL_ID_LIST_SEG_EST_CELLS,
		GSM0808_IE_CELL_ID_LIST_SEG_CELLS_TBE, GSM0808_IE_CELL_ID_LIST_SEG_REL_CELLS,
		GSM0808_IE_CELL_ID_LIST_SEG_NE_CELLS,
	};
	static const uint8_t sequences[][2] = { { 0, 0 }, { 3, 1 }, { 15, 15 }, { 1, 16 } };
	/* Segments laid out as 3.2.2.27a has them: segment 1 of 2, then each discriminator
	 * with two cells. */
	static const struct {
		uint8_t len;
		uint8_t bytes[20];
	} spec[] = {
		{ 16, { 0x21, 0x00, 0x62, 0xf2, 0x24, 0x12, 0x34, 0x00, 0x05, 0x62, 0xf2, 0x24, 0x12, 0x34, 0x00, 0x06 } },
		{ 13, { 0x21, 0x01, 0x62, 0xf2, 0x24, 0x12, 0x34, 0x00, 0x05, 0x12, 0x34, 0x00, 0x06 } },
		{ 11, { 0x21, 0x02, 0x62, 0xf2, 0x24, 0x12, 0x34, 0x00, 0x05, 0x00, 0x06 } },
		{ 2, { 0x21, 0x03 } },
		{ 12, { 0x21, 0x04, 0x62, 0xf2, 0x24, 0x12, 0x34, 0x62, 0xf2, 0x24, 0x43, 0x21 } },
		{ 6, { 0x21, 0x05, 0x12, 0x34, 0x43, 0x21 } },
		{ 2, { 0x21, 0x06 } },
		{ 8, { 0x21, 0x07, 0x62, 0xf2, 0x24, 0x13, 0x00, 0x14 } },
	};
	struct gsm0808_cell_id_list_segment segment;
	uint8_t bytes[24];

	for (size_t k = 0; k < ARRAY_SIZE(kinds); k++) {
		segment.seq_last = 2;
		segment.seq_number = 1;
		for (unsigned count = 0; count <= 2; count++) {
			segment.cil = make_list(kinds[k], 0, count);
			for (size_t t = 0; t < ARRAY_SIZE(ie_types); t++)
				record_segment_encode(ie_types[t], &segment);
		}
	}
	segment.cil = make_list(CELL_IDENT_LAC, 0, 1);
	for (size_t i = 0; i < ARRAY_SIZE(sequences); i++) {
		segment.seq_last = sequences[i][0];
		segment.seq_number = sequences[i][1];
		record_segment_encode(GSM0808_IE_CELL_ID_LIST_SEGMENT, &segment);
	}
	segment.seq_last = segment.seq_number = 0;
	for (unsigned count = 35; count <= 37; count++) {
		segment.cil = make_list(CELL_IDENT_WHOLE_GLOBAL, 0, count);
		record_segment_encode(GSM0808_IE_CELL_ID_LIST_SEGMENT, &segment);
	}

	source = "spec";
	for (size_t i = 0; i < ARRAY_SIZE(spec); i++)
		for (size_t len = 0; len <= spec[i].len; len++)
			record_segment_decode(spec[i].bytes, len);
	source = "sweep";
	digits(bytes + 2, sizeof(bytes) - 2);
	for (unsigned first = 0; first <= 0xff; first++) {
		bytes[0] = first;
		bytes[1] = CELL_IDENT_LAC;
		record_segment_decode(bytes, 4);
	}
	bytes[0] = 0x21;
	for (unsigned second = 0; second <= 0xff; second++) {
		bytes[1] = second;
		record_segment_decode(bytes, sizeof(bytes));
	}
}

/* ---- Matching ---- */

static void record_match(const struct gsm0808_cell_id *a, const struct gsm0808_cell_id *b)
{
	FILE *f = start(MATCH);

	cell_fields(f, "a_", a);
	cell_fields(f, "b_", b);
	fprintf(f, ",\"match\":%d,\"exact\":%d}\n", gsm0808_cell_ids_match(a, b, false),
		gsm0808_cell_ids_match(a, b, true));
}

static void sweep_matches(void)
{
	for (size_t a = 0; a < ARRAY_SIZE(samples); a++)
		for (size_t b = 0; b < ARRAY_SIZE(samples); b++)
			record_match(&samples[a], &samples[b]);

	for (size_t a = 0; a < ARRAY_SIZE(samples); a++) {
		for (size_t k = 0; k < ARRAY_SIZE(kinds); k++) {
			struct gsm0808_cell_id_list2 list = { .id_discr = kinds[k] };
			FILE *f;

			/* The kind's samples, last to first and then first to last. */
			for (size_t i = ARRAY_SIZE(samples); i-- > 0;)
				if (samples[i].id_discr == kinds[k] && has_values(kinds[k]))
					list.id_list[list.id_list_len++] = samples[i].id;
			for (size_t i = 0; i < ARRAY_SIZE(samples); i++)
				if (samples[i].id_discr == kinds[k] && has_values(kinds[k]))
					list.id_list[list.id_list_len++] = samples[i].id;

			f = start(LIST_MATCH);
			cell_fields(f, "a_", &samples[a]);
			list_fields(f, "", &list);
			/* The index for each number of matches to skip, until there is none. */
			for (int exact = 0; exact <= 1; exact++) {
				int index;

				fprintf(f, ",\"%s\":\"", exact ? "exact" : "matches");
				for (unsigned nr = 0; nr <= MAXLEN; nr++) {
					index = gsm0808_cell_id_matches_list(&samples[a], &list, nr, exact);
					if (index < 0) {
						CHECK(index == -1);
						break;
					}
					fprintf(f, "%s%d", nr ? " " : "", index);
				}
				fprintf(f, "\"");
			}
			fprintf(f, "}\n");
		}
	}
}

/* ---- CGI conversions ---- */

static void record_to_cgi(const struct gsm0808_cell_id *cid)
{
	const union gsm0808_cell_id_u base = {
		.global = { { PLMN(777, 7, true), 7777 }, 7777 }
	};
	union gsm0808_cell_id_u cgi = base;
	int rc = gsm0808_cell_id_to_cgi(&cgi.global, cid);
	FILE *f = start(TO_CGI);

	cell_fields(f, "", cid);
	fprintf(f, ",\"rc\":%d", rc);
	cells(f, "to_", CELL_IDENT_WHOLE_GLOBAL, &cgi, 1);
	fprintf(f, "}\n");
}

static void sweep_cgi(void)
{
	for (size_t i = 0; i < ARRAY_SIZE(samples); i++)
		record_to_cgi(&samples[i]);
	for (unsigned discr = 0; discr <= 0xff; discr++) {
		struct gsm0808_cell_id cid;
		FILE *f;

		memset(&cid, GUARD, sizeof(cid));
		gsm0808_cell_id_from_cgi(&cid, discr, &samples[0].id.global);
		CHECK(cid.id_discr == discr);
		f = start(FROM_CGI);
		cell_fields(f, "from_", &samples[0]);
		cell_fields(f, "", &cid);
		fprintf(f, "}\n");
	}
}

/* ---- Names ---- */

static void record_list_name(const struct gsm0808_cell_id_list2 *cil, size_t size)
{
	char buf[4096];
	int rc;
	FILE *f;

	CHECK(size < sizeof(buf));
	memset(buf, GUARD, sizeof(buf));
	rc = gsm0808_cell_id_list_name_buf(buf, size, cil);
	CHECK(untouched(buf + size, sizeof(buf) - size));
	CHECK(size == 0 || memchr(buf, 0, size));
	f = start(LIST_NAME);
	list_fields(f, "", cil);
	fprintf(f, ",\"size\":%zu,\"rc\":%d", size, rc);
	hex_bytes(f, "text", buf, size ? strlen(buf) : 0);
	fprintf(f, "}\n");
}

static void sweep_names(void)
{
	struct gsm0808_cell_id_list2 cil;

	for (unsigned discr = 0; discr <= 0xff; discr++) {
		const char *text = gsm0808_cell_id_discr_name(discr);
		FILE *f = start(DISCR_NAME);

		fprintf(f, ",\"value\":%u", discr);
		hex_bytes(f, "text", text, strlen(text));
		fprintf(f, "}\n");
	}
	for (size_t i = 0; i < ARRAY_SIZE(samples); i++) {
		const char *text = gsm0808_cell_id_name(&samples[i]);
		FILE *f = start(CELL_NAME);

		cell_fields(f, "", &samples[i]);
		hex_bytes(f, "text", text, strlen(text));
		fprintf(f, "}\n");
	}
	for (size_t k = 0; k < ARRAY_SIZE(kinds); k++) {
		for (unsigned count = 0; count <= 3; count++) {
			cil = make_list(kinds[k], 0, has_values(kinds[k]) ? count : 0);
			record_list_name(&cil, 1024);
		}
	}
	cil = make_list(CELL_IDENT_WHOLE_GLOBAL, 0, MAXLEN);
	record_list_name(&cil, 1024);
	record_list_name(&cil, 4095);
	cil = make_list(CELL_IDENT_LAC_AND_CI, 0, 2);
	for (size_t size = 0; size <= 36; size++)
		record_list_name(&cil, size);
}

/* ---- Upstream's tests ---- */

static void upstream_lists(void)
{
	test_gsm0808_enc_dec_cell_id_list_lac();
	test_gsm0808_enc_dec_cell_id_list_single_lac();
	test_gsm0808_enc_dec_cell_id_list_multi_lac();
	test_gsm0808_enc_dec_cell_id_list_bss();
	test_gsm0808_enc_dec_cell_id_list_multi_lai_and_lac();
	test_gsm0808_enc_dec_cell_id_list_multi_ci();
	test_gsm0808_enc_dec_cell_id_list_multi_lac_and_ci();
	test_gsm0808_enc_dec_cell_id_list_multi_global();
	test_gsm0808_dec_cell_id_list_srvcc();
	test_cell_id_list_add();
	test_gsm0808_enc_dec_cell_id_lac();
	test_gsm0808_enc_dec_cell_id_bss();
	test_gsm0808_enc_dec_cell_id_no_cell();
	test_gsm0808_enc_dec_cell_id_lai_and_lac();
	test_gsm0808_enc_dec_cell_id_ci();
	test_gsm0808_enc_dec_cell_id_lac_and_ci();
	test_gsm0808_enc_dec_cell_id_global();
	test_gsm0808_enc_dec_cell_id_global_ps();
}

static void upstream_matching(void)
{
	test_cell_id_matching();
	test_cell_id_list_matching(true);
	test_cell_id_list_matching(false);
	test_gsm0808_cell_id_to_from_cgi();
}

/* Runs upstream's tests and fails unless .ok has their output, starting at a line. */
static void check_upstream(void (*tests)(void), const char *ok)
{
	FILE *saved = stdout;
	const char *found;
	char *text;
	size_t size;

	fflush(stdout);
	stdout = open_memstream(&text, &size);
	CHECK(stdout);
	tests();
	fclose(stdout);
	stdout = saved;
	found = strstr(ok, text);
	if (size == 0 || !found || (found != ok && found[-1] != '\n')) {
		fwrite(text, 1, size, stderr);
		fail("the output of upstream's tests differs");
	}
	free(text);
}

/* Upstream's own inputs: its matching and conversion tables and its SRVCC capture. */
static void record_upstream(void)
{
	static const uint8_t srvcc[] = { 0x0b, 0x2, 0xf2, 0x10, 0x4e, 0x20, 0x15, 0xbe };

	source = "upstream";
	record_list_decode(srvcc, sizeof(srvcc));
	for (size_t i = 0; i < ARRAY_SIZE(test_cell_id_matching_tests); i++)
		record_match(&test_cell_id_matching_tests[i].id, &test_cell_id_matching_tests[i].match_id);
	for (size_t i = 0; i < ARRAY_SIZE(test_gsm0808_cell_id_to_from_cgi_data); i++)
		record_to_cgi(&test_gsm0808_cell_id_to_from_cgi_data[i]);
	source = "sweep";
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

int main(int argc, char **argv)
{
	char *ok;

	if (argc != 2) {
		fprintf(stderr, "usage: %s gsm0808_test.ok\n", argv[0]);
		return EXIT_FAILURE;
	}
	for (size_t i = 0; i < SECTION_COUNT; i++) {
		sections[i] = open_memstream(&section_text[i], &section_size[i]);
		CHECK(sections[i]);
	}

	ok = read_file(argv[1]);
	check_upstream(upstream_lists, ok);
	check_upstream(upstream_matching, ok);
	free(ok);
	record_upstream();
	sweep_names();
	sweep_items();
	sweep_lists();
	sweep_cells();
	sweep_segments();
	sweep_matches();
	sweep_cgi();

	printf("{\"schema\":\"gsm0808_cell_id-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	for (size_t i = 0; i < SECTION_COUNT; i++) {
		fclose(sections[i]);
		fwrite(section_text[i], 1, section_size[i], stdout);
		free(section_text[i]);
	}
	return EXIT_SUCCESS;
}
