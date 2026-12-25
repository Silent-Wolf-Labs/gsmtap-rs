/*
 * Reference harness for libosmogsm's BSSMAP-LE (3GPP TS 49.031): osmo_bssap_le_enc(),
 * osmo_bssap_le_dec(), osmo_bssmap_le_msgt(), osmo_bssmap_le_msgt_names and
 * osmo_bssap_le_pdu_to_str_buf() with its _c variant.
 *
 * Calls the API directly and writes NDJSON: a metadata line, then one section per function.
 * Values are strings, "-" where there is none. "pdu" has the fields of a message that are
 * present, as "key=value" with spaces between them. See the README.
 *
 * There is no record of osmo_bssmap_le_iei_names, which libosmogsm doesn't export.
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
#include <osmocom/gsm/bssmap_le.h>

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"

static void fail(const char *what)
{
	fprintf(stderr, "reference expectation failed: %s\n", what);
	exit(EXIT_FAILURE);
}

#define CHECK(condition) do { if (!(condition)) fail(#condition); } while (0)

static void octets_out(const void *data, size_t length)
{
	for (size_t i = 0; i < length; i++)
		printf("%02x", ((const uint8_t *)data)[i]);
}

static void hex(const char *key, const void *data, size_t length)
{
	printf(",\"%s\":\"", key);
	octets_out(data, length);
	printf("\"");
}

static void number(const char *key, int value)
{
	printf(",\"%s\":\"%d\"", key, value);
}

/* ---- The fields of a message ---- */

static const char *separator;

static void field(const char *key)
{
	printf("%s%s=", separator, key);
	separator = " ";
}

static void cell_out(const struct gsm0808_cell_id *cell)
{
	struct osmo_location_area_id lai = {};
	unsigned ci = 0, sac = 0;

	switch (cell->id_discr) {
	case CELL_IDENT_WHOLE_GLOBAL:
		lai = cell->id.global.lai;
		ci = cell->id.global.cell_identity;
		break;
	case CELL_IDENT_WHOLE_GLOBAL_PS:
		lai = cell->id.global_ps.rai.lac;
		ci = cell->id.global_ps.cell_identity;
		break;
	case CELL_IDENT_LAC_AND_CI:
		lai.lac = cell->id.lac_and_ci.lac;
		ci = cell->id.lac_and_ci.ci;
		break;
	case CELL_IDENT_CI:
		ci = cell->id.ci;
		break;
	case CELL_IDENT_LAI_AND_LAC:
		lai = cell->id.lai_and_lac;
		break;
	case CELL_IDENT_LAC:
		lai.lac = cell->id.lac;
		break;
	case CELL_IDENT_SAI:
		lai = cell->id.sai.lai;
		sac = cell->id.sai.sac;
		break;
	default:
		break;
	}
	field("cell");
	printf("%d.%u.%u.%u.%u.%u.%u", cell->id_discr, lai.plmn.mcc, lai.plmn.mnc,
	       lai.plmn.mnc_3_digits, lai.lac, ci, sac);
}

static void apdu_out(const struct bsslap_pdu *apdu)
{
	unsigned cell_id = 0, ta = 0, cause = 0;
	uint8_t chan_desc[3] = {};

	switch (apdu->msg_type) {
	case BSSLAP_MSGT_TA_RESPONSE:
		cell_id = apdu->ta_response.cell_id;
		ta = apdu->ta_response.ta;
		break;
	case BSSLAP_MSGT_REJECT:
		cause = apdu->reject;
		break;
	case BSSLAP_MSGT_RESET:
		cell_id = apdu->reset.cell_id;
		ta = apdu->reset.ta;
		memcpy(chan_desc, &apdu->reset.chan_desc, 3);
		cause = apdu->reset.cause;
		break;
	case BSSLAP_MSGT_ABORT:
		cause = apdu->abort;
		break;
	case BSSLAP_MSGT_TA_LAYER3:
		ta = apdu->ta_layer3.ta;
		break;
	default:
		break;
	}
	field("apdu");
	printf("%u.%u.%u.", apdu->msg_type, cell_id, ta);
	octets_out(chan_desc, 3);
	printf(".%u", cause);
}

static void identity_out(const char *key, const struct osmo_mobile_identity *mi)
{
	if (mi->type == GSM_MI_TYPE_NONE)
		return;
	field(key);
	switch (mi->type) {
	case GSM_MI_TYPE_IMSI:
		printf("%u.%s", mi->type, mi->imsi);
		break;
	case GSM_MI_TYPE_IMEI:
		printf("%u.%s", mi->type, mi->imei);
		break;
	case GSM_MI_TYPE_IMEISV:
		printf("%u.%s", mi->type, mi->imeisv);
		break;
	default:
		printf("%u.%u", mi->type, mi->tmsi);
		break;
	}
}

static void lcs_cause_out(const struct lcs_cause_ie *cause)
{
	if (!cause->present && !cause->cause_val && !cause->diag_val_present)
		return;
	field("lcs");
	printf("%u.%u.", cause->present, cause->cause_val);
	cause->diag_val_present ? printf("%u", cause->diag_val) : printf("-");
}

/* The fields that are present. The location type and cell of a request always are. */
static void pdu_out(const struct bssmap_le_pdu *pdu)
{
	const struct bssmap_le_perform_loc_req *req = &pdu->perform_loc_req;
	const struct bssmap_le_perform_loc_resp *resp = &pdu->perform_loc_resp;
	size_t len = sizeof(resp->location_estimate);

	number("type", pdu->msg_type);
	printf(",\"pdu\":\"");
	separator = "";
	switch (pdu->msg_type) {
	case BSSMAP_LE_MSGT_RESET:
		field("cause");
		printf("%d", (int)pdu->reset);
		break;
	case BSSMAP_LE_MSGT_PERFORM_LOC_REQ:
		field("location");
		printf("%u.%u", req->location_type.location_information,
		       req->location_type.positioning_method);
		cell_out(&req->cell_id);
		if (req->lcs_client_type_present) {
			field("client");
			printf("%u", req->lcs_client_type);
		}
		if (req->lcs_priority_present) {
			field("priority");
			printf("%u", req->lcs_priority);
		}
		if (req->lcs_qos_present) {
			field("qos");
			octets_out(&req->lcs_qos, 4);
		}
		if (req->apdu_present)
			apdu_out(&req->apdu);
		identity_out("imsi", &req->imsi);
		identity_out("imei", &req->imei);
		break;
	case BSSMAP_LE_MSGT_PERFORM_LOC_RESP:
		if (resp->location_estimate_present) {
			/* Without the zeros after it. */
			while (len > 1 && !((const uint8_t *)&resp->location_estimate)[len - 1])
				len--;
			field("estimate");
			octets_out(&resp->location_estimate, len);
		}
		lcs_cause_out(&resp->lcs_cause);
		break;
	case BSSMAP_LE_MSGT_PERFORM_LOC_ABORT:
		lcs_cause_out(&pdu->perform_loc_abort);
		break;
	case BSSMAP_LE_MSGT_CONN_ORIENTED_INFO:
		apdu_out(&pdu->conn_oriented_info.apdu);
		break;
	default:
		break;
	}
	printf("\"");
}

/* ---- Calls ---- */

static void encode_discr(unsigned discr, const struct bssmap_le_pdu *bssmap_le)
{
	const struct bssap_le_pdu pdu = { .discr = discr, .bssmap_le = *bssmap_le };
	struct msgb *msg = osmo_bssap_le_enc(&pdu);
	void *ctx = talloc_named_const(NULL, 0, "text");
	char text[128], small[8];
	int len = osmo_bssap_le_pdu_to_str_buf(text, sizeof(text), &pdu);

	CHECK(len == (int)strlen(text));
	CHECK(osmo_bssap_le_pdu_to_str_buf(small, sizeof(small), &pdu) == len);
	CHECK(strlen(small) == 7 && !strncmp(small, text, 7));
	CHECK(!strcmp(osmo_bssap_le_pdu_to_str_c(ctx, &pdu), text));
	talloc_free(ctx);

	printf("{\"kind\":\"encode\"");
	number("discr", discr);
	pdu_out(bssmap_le);
	printf(",\"text\":\"%s\"", text);
	if (msg) {
		CHECK(msg->l2h == msg->data && !msg->l3h);
		CHECK(msgb_headroom(msg) == 510 && msg->data_len == 1024);
		hex("out", msg->data, msg->len);
		msgb_free(msg);
	} else {
		printf(",\"out\":\"-\"");
	}
	printf("}\n");
}

static void encode(const struct bssmap_le_pdu *pdu)
{
	encode_discr(BSSAP_LE_MSG_DISCR_BSSMAP_LE, pdu);
}

static struct msgb *received(const uint8_t *data, size_t len)
{
	struct msgb *msg = msgb_alloc(1024, "decode");

	CHECK(msg && len <= 512);
	memcpy(msg->data, data, len);
	msgb_put(msg, len);
	msg->l2h = msg->data;
	return msg;
}

/* Decodes the octets after the L2 header pointer, with the BSSAP-LE header. */
static void decode_raw(const uint8_t *data, size_t len)
{
	struct msgb *msg = received(data, len);
	struct osmo_bssap_le_err *err = NULL;
	struct bssap_le_pdu out;
	void *ctx = talloc_named_const(NULL, 0, "decode");
	int rc;

	memset(&out, 0x55, sizeof(out));
	rc = osmo_bssap_le_dec(&out, &err, ctx, msg);
	CHECK(!err == !rc);
	CHECK(!err || err->rc == rc);
	/* The error of the BSSMAP-LE part never gets out. */
	CHECK(!err || (!err->bssmap_le_err && !err->dtap_err));

	if (!rc && out.bssmap_le.msg_type == BSSMAP_LE_MSGT_PERFORM_LOC_REQ) {
		const struct bssmap_le_perform_loc_req *req = &out.bssmap_le.perform_loc_req;

		CHECK(req->more_items == (req->lcs_priority_present || req->lcs_qos_present));
		CHECK(!req->more_items2);
	}
	CHECK(out.discr == 0);

	printf("{\"kind\":\"decode\"");
	hex("in", data, len);
	number("rc", rc);
	pdu_out(&out.bssmap_le);
	printf(",\"log\":\"%s\"}\n", err ? err->logmsg : "-");
	talloc_free(ctx);
	msgb_free(msg);
}

/* ---- Messages in octets ---- */

struct octets {
	size_t len;
	uint8_t data[512];
};

static void add(struct octets *to, const void *data, size_t len)
{
	CHECK(to->len + len <= sizeof(to->data));
	if (len)
		memcpy(to->data + to->len, data, len);
	to->len += len;
}

#define ADD(to, ...) do { \
		const uint8_t octets_[] = { __VA_ARGS__ }; \
		add(to, octets_, sizeof(octets_)); \
	} while (0)

static void add_tlv(struct octets *to, uint8_t iei, const void *value, size_t len)
{
	CHECK(len <= 255);
	ADD(to, iei, len);
	add(to, value, len);
}

/* Decodes a message after a header with its length. */
static void decode(const struct octets *msg)
{
	struct octets pdu = { .len = 2, .data = { BSSAP_LE_MSG_DISCR_BSSMAP_LE, msg->len } };

	CHECK(msg->len <= 255);
	add(&pdu, msg->data, msg->len);
	decode_raw(pdu.data, pdu.len);
}

/* The elements that C decodes, in the order it writes them. */
static const struct element { uint8_t iei; size_t len; uint8_t data[16]; } elements[] = {
	{ BSSMAP_LE_IEI_CAUSE, 1, { 0x20 } },
	{ BSSMAP_LE_IEI_LOCATION_TYPE, 1, { 0x00 } },
	{ BSSMAP_LE_IEI_CELL_ID, 5, { 0x01, 0x00, 0x17, 0x00, 0x2a } },
	{ BSSMAP_LE_IEI_LCS_CLIENT_TYPE, 1, { 0x20 } },
	{ BSSMAP_LE_IEI_LCS_PRIORITY, 1, { 0x01 } },
	{ BSSMAP_LE_IEI_LCS_QoS, 4, { 0x01, 0x92, 0x85, 0x40 } },
	{ BSSMAP_LE_IEI_APDU, 4, { 0x01, 0x0d, 0x01, 0x17 } },
	{ BSSMAP_LE_IEI_IMSI, 6, { 0x11, 0x32, 0x54, 0x76, 0x98, 0xf0 } },
	{ BSSMAP_LE_IEI_IMEI, 8, { 0x1a, 0x32, 0x54, 0x76, 0x98, 0x10, 0x32, 0x54 } },
	{ BSSMAP_LE_IEI_GEO_LOCATION, 8, { 0x10, 1, 2, 3, 4, 5, 6, 123 } },
	{ BSSMAP_LE_IEI_LCS_CAUSE, 2, { 0x05, 0x02 } },
};
enum {
	CAUSE = 1 << 0, LOCATION_TYPE = 1 << 1, CELL_ID = 1 << 2, CLIENT = 1 << 3,
	PRIORITY = 1 << 4, QOS = 1 << 5, APDU = 1 << 6, IMSI = 1 << 7, IMEI = 1 << 8,
	ESTIMATE = 1 << 9, LCS_CAUSE = 1 << 10, EVERY = (1 << 11) - 1,
};
enum { REQUEST = LOCATION_TYPE | CELL_ID };

static const struct { uint8_t msg_type; unsigned mandatory, optional; } messages[] = {
	{ BSSMAP_LE_MSGT_RESET, CAUSE, 0 },
	{ BSSMAP_LE_MSGT_RESET_ACK, 0, 0 },
	{ BSSMAP_LE_MSGT_PERFORM_LOC_REQ, REQUEST, CLIENT | PRIORITY | QOS | APDU | IMSI | IMEI },
	{ BSSMAP_LE_MSGT_PERFORM_LOC_RESP, 0, ESTIMATE | LCS_CAUSE },
	{ BSSMAP_LE_MSGT_PERFORM_LOC_ABORT, LCS_CAUSE, 0 },
	{ BSSMAP_LE_MSGT_CONN_ORIENTED_INFO, APDU, 0 },
};

static void add_element(struct octets *msg, const struct element *e)
{
	if (e->iei == BSSMAP_LE_IEI_APDU) {
		ADD(msg, e->iei, 0, e->len);
		add(msg, e->data, e->len);
	} else {
		add_tlv(msg, e->iei, e->data, e->len);
	}
}

static struct octets message(uint8_t msg_type, unsigned which)
{
	struct octets msg = { .len = 1, .data = { msg_type } };

	for (size_t i = 0; i < ARRAY_SIZE(elements); i++)
		if (which & (1 << i))
			add_element(&msg, &elements[i]);
	return msg;
}

/*
 * Appends an element that C only skips, as its figure in TS 49.031 clause 10 has it, not as
 * C's table does. Returns false if there is none with this identifier.
 */
static bool add_skipped(struct octets *msg, uint8_t iei)
{
	uint8_t value[32];

	for (size_t i = 0; i < sizeof(value); i++)
		value[i] = 0x11 + i;
	switch (iei) {
	case BSSMAP_LE_IEI_GANSS_LOCATION_TYPE:
	case BSSMAP_LE_IEI_CHOSEN_CHAN:
	case BSSMAP_LE_IEI_RET_ERR_REQ:
	case BSSMAP_LE_IEI_RET_ERR_CAUSE:
	case BSSMAP_LE_IEI_MTA_ACC_SEC_RQD:
		ADD(msg, iei, 1, 1);
		return true;
	case BSSMAP_LE_IEI_POSITIONING_DATA:
	case BSSMAP_LE_IEI_GANSS_POS_DATA:
	case BSSMAP_LE_IEI_VELOCITY_DATA:
	case BSSMAP_LE_IEI_NET_ELEM_ID:
	case BSSMAP_LE_IEI_REQ_GPS_ASS_D:
	case BSSMAP_LE_IEI_REQ_GANSS_ASS_D:
	case BSSMAP_LE_IEI_SEGMENTATION:
	case BSSMAP_LE_IEI_CLASSMARK3_INFO:
	case BSSMAP_LE_IEI_LCS_CAPABILITY:
	case BSSMAP_LE_IEI_PKT_MEAS_REP:
	case BSSMAP_LE_IEI_CELL_ID_LIST:
	case BSSMAP_LE_IEI_CELL_INFO_LIST:
	case BSSMAP_LE_IEI_SHORT_ID_SET:
		add_tlv(msg, iei, value, 5);
		return true;
	case BSSMAP_LE_IEI_DECIPH_KEYS:
		add_tlv(msg, iei, value, 15);
		return true;
	/* These have no length octet. */
	case BSSMAP_LE_IEI_BSS_MLAT_CAP:
	case BSSMAP_LE_IEI_BTS_RX_ACC_LVL:
	case BSSMAP_LE_IEI_MLAT_METHOD:
	case BSSMAP_LE_IEI_MS_SYNC_ACC:
	case BSSMAP_LE_IEI_SHORT_BSS_ID:
	case BSSMAP_LE_IEI_SHORT_ID:
	case BSSMAP_LE_IEI_COVERAGE_CLASS:
		ADD(msg, iei, 3);
		return true;
	case BSSMAP_LE_IEI_MLAT_TA:
	case BSSMAP_LE_IEI_RANDOM_ID:
		ADD(msg, iei, 0x01, 0x23);
		return true;
	case BSSMAP_LE_IEI_RANDOM_ID_SET:
		ADD(msg, iei);
		add(msg, value, 18);
		return true;
	default:
		return false;
	}
}

/* ---- Sections ---- */

static void names(void)
{
	for (unsigned code = 0; code <= 0xff; code++)
		printf("{\"kind\":\"name\",\"type\":\"%u\",\"text\":\"%s\"}\n", code,
		       osmo_bssmap_le_msgt_name(code));
}

static void message_types(void)
{
	uint8_t data[3];

	CHECK((int)osmo_bssmap_le_msgt(NULL, 3) == -1);
	for (unsigned code = 0; code <= 0xff; code++)
		for (unsigned discr = 0; discr <= 1; discr++)
			for (unsigned len = 0; len <= 3; len++) {
				if ((code != BSSMAP_LE_MSGT_RESET) && len < 3)
					continue;
				data[0] = discr;
				data[1] = 1;
				data[2] = code;
				printf("{\"kind\":\"msgt\"");
				hex("in", data, len);
				number("rc", osmo_bssmap_le_msgt(data, len));
				printf("}\n");
			}
}

static struct bsslap_pdu apdu(uint8_t msg_type)
{
	struct bsslap_pdu pdu = { .msg_type = msg_type };

	switch (msg_type) {
	case BSSLAP_MSGT_TA_RESPONSE:
		pdu.ta_response.cell_id = 0x1234;
		pdu.ta_response.ta = 42;
		break;
	case BSSLAP_MSGT_REJECT:
		pdu.reject = BSSLAP_CAUSE_CONGESTION;
		break;
	case BSSLAP_MSGT_RESET:
		pdu.reset.cell_id = 0x1234;
		pdu.reset.ta = 42;
		memcpy(&pdu.reset.chan_desc, (const uint8_t[]){ 0x0a, 0xb2, 0xf5 }, 3);
		pdu.reset.cause = BSSLAP_CAUSE_INTRA_BSS_HO;
		break;
	case BSSLAP_MSGT_ABORT:
		pdu.abort = BSSLAP_CAUSE_INTER_BSS_HO;
		break;
	case BSSLAP_MSGT_TA_LAYER3:
		pdu.ta_layer3.ta = 23;
		break;
	default:
		break;
	}
	return pdu;
}

static struct bssmap_le_pdu request(void)
{
	return (struct bssmap_le_pdu){
		.msg_type = BSSMAP_LE_MSGT_PERFORM_LOC_REQ,
		.perform_loc_req = {
			.cell_id = {
				.id_discr = CELL_IDENT_LAC_AND_CI,
				.id.lac_and_ci = { .lac = 23, .ci = 42 },
			},
		},
	};
}

static struct bssmap_le_pdu request_with(unsigned which)
{
	struct bssmap_le_pdu pdu = request();
	struct bssmap_le_perform_loc_req *req = &pdu.perform_loc_req;

	if (which & CLIENT) {
		req->lcs_client_type_present = true;
		req->lcs_client_type = BSSMAP_LE_LCS_CTYPE_EMERG_SVC_UNSPECIFIED;
	}
	if (which & PRIORITY) {
		req->more_items = true;
		req->lcs_priority_present = true;
		req->lcs_priority = 1;
	}
	if (which & QOS) {
		req->more_items = true;
		req->lcs_qos_present = true;
		memcpy(&req->lcs_qos, (const uint8_t[]){ 0x03, 0x92, 0x85, 0x80 }, 4);
	}
	if (which & APDU) {
		req->apdu_present = true;
		req->apdu = apdu(BSSLAP_MSGT_TA_LAYER3);
	}
	if (which & IMSI) {
		req->imsi.type = GSM_MI_TYPE_IMSI;
		OSMO_STRLCPY_ARRAY(req->imsi.imsi, "1234567890");
	}
	if (which & IMEI) {
		req->imei.type = GSM_MI_TYPE_IMEI;
		OSMO_STRLCPY_ARRAY(req->imei.imei, "123456789012345");
	}
	return pdu;
}

static void encode_requests(void)
{
	static const unsigned optional[] = { CLIENT, PRIORITY, QOS, APDU, IMSI, IMEI };
	static const uint8_t cells[] = {
		CELL_IDENT_WHOLE_GLOBAL, CELL_IDENT_LAC_AND_CI, CELL_IDENT_CI, CELL_IDENT_NO_CELL,
		CELL_IDENT_LAI_AND_LAC, CELL_IDENT_LAC, CELL_IDENT_BSS, CELL_IDENT_SAI,
		CELL_IDENT_WHOLE_GLOBAL_PS,
	};
	static const char digits[] = "12345678901234567";
	const struct osmo_location_area_id lai = {
		.plmn = { .mcc = 262, .mnc = 42 }, .lac = 0x1234,
	};
	struct bssmap_le_pdu pdu;
	struct bssmap_le_perform_loc_req *req = &pdu.perform_loc_req;

	for (unsigned which = 0; which < 1 << ARRAY_SIZE(optional); which++) {
		unsigned elements = 0;

		for (unsigned i = 0; i < ARRAY_SIZE(optional); i++)
			if (which & (1 << i))
				elements |= optional[i];
		pdu = request_with(elements);
		encode(&pdu);
	}
	/* The priority and quality of service count only with more_items. */
	pdu = request_with(PRIORITY | QOS);
	req->more_items = false;
	{
		const struct bssap_le_pdu in = { .bssmap_le = pdu };
		struct msgb *msg = osmo_bssap_le_enc(&in);

		CHECK(msg && msg->len == 2 + 1 + 3 + 7);
		msgb_free(msg);
	}
	for (unsigned information = 0; information <= 4; information++)
		for (unsigned method = 0; method <= 6; method++) {
			pdu = request();
			req->location_type.location_information = information;
			req->location_type.positioning_method = method;
			encode(&pdu);
		}
	for (size_t i = 0; i < ARRAY_SIZE(cells); i++) {
		pdu = request();
		memset(&req->cell_id, 0, sizeof(req->cell_id));
		req->cell_id.id_discr = cells[i];
		switch (cells[i]) {
		case CELL_IDENT_WHOLE_GLOBAL:
			req->cell_id.id.global.lai = lai;
			req->cell_id.id.global.cell_identity = 0x5678;
			break;
		case CELL_IDENT_WHOLE_GLOBAL_PS:
			req->cell_id.id.global_ps.rai.lac = lai;
			req->cell_id.id.global_ps.cell_identity = 0x5678;
			break;
		case CELL_IDENT_LAC_AND_CI:
			req->cell_id.id.lac_and_ci.lac = 0x1234;
			req->cell_id.id.lac_and_ci.ci = 0x5678;
			break;
		case CELL_IDENT_CI:
			req->cell_id.id.ci = 0x5678;
			break;
		case CELL_IDENT_LAI_AND_LAC:
			req->cell_id.id.lai_and_lac = lai;
			break;
		case CELL_IDENT_LAC:
			req->cell_id.id.lac = 0x1234;
			break;
		case CELL_IDENT_SAI:
			req->cell_id.id.sai.lai = lai;
			req->cell_id.id.sai.sac = 0x5678;
			break;
		default:
			break;
		}
		encode(&pdu);
	}
	for (unsigned octet = 0; octet <= 0xff; octet++) {
		pdu = request_with(CLIENT | PRIORITY | QOS);
		req->lcs_client_type = octet;
		encode(&pdu);
		pdu = request_with(CLIENT | PRIORITY | QOS);
		req->lcs_priority = octet;
		encode(&pdu);
		for (unsigned i = 0; i < 4; i++) {
			pdu = request_with(CLIENT | PRIORITY | QOS);
			((uint8_t *)&req->lcs_qos)[i] = octet;
			encode(&pdu);
		}
		pdu = request_with(CLIENT | APDU);
		req->apdu = apdu(octet);
		encode(&pdu);
	}
	/* Each type of identity in either place, and any number of digits. */
	for (unsigned type = 0; type <= 5; type++) {
		pdu = request();
		req->imsi.type = type;
		if (type != GSM_MI_TYPE_TMSI)
			OSMO_STRLCPY_ARRAY(req->imsi.imeisv, "123456789012345");
		req->imei = req->imsi;
		if (type)
			encode(&pdu);
	}
	for (int len = 0; len <= 15; len++) {
		pdu = request();
		req->imsi.type = GSM_MI_TYPE_IMSI;
		snprintf(req->imsi.imsi, sizeof(req->imsi.imsi), "%.*s", len, digits);
		encode(&pdu);
		pdu = request();
		req->imei.type = GSM_MI_TYPE_IMEI;
		snprintf(req->imei.imei, sizeof(req->imei.imei), "%.*s", len, digits);
		encode(&pdu);
	}
	pdu = request_with(IMSI);
	req->imsi.imsi[3] = 'a';
	encode(&pdu);
}

static void encode_others(void)
{
	struct bssmap_le_pdu pdu;

	for (unsigned type = 0; type <= 0xff; type++) {
		pdu = (struct bssmap_le_pdu){ .msg_type = type };
		if (type == BSSMAP_LE_MSGT_CONN_ORIENTED_INFO)
			pdu.conn_oriented_info.apdu = apdu(BSSLAP_MSGT_TA_REQUEST);
		if (type != BSSMAP_LE_MSGT_PERFORM_LOC_REQ)
			encode(&pdu);
		pdu = (struct bssmap_le_pdu){
			.msg_type = BSSMAP_LE_MSGT_RESET,
			.reset = type,
		};
		encode(&pdu);
		pdu.reset = 0x8000 | (type & 0x70) << 8 | type;
		encode(&pdu);
		pdu = (struct bssmap_le_pdu){
			.msg_type = BSSMAP_LE_MSGT_CONN_ORIENTED_INFO,
			.conn_oriented_info.apdu = apdu(type),
		};
		encode(&pdu);
		for (unsigned diag = 0; diag <= 1; diag++) {
			const struct lcs_cause_ie cause = {
				.present = true, .cause_val = type,
				.diag_val_present = diag, .diag_val = diag ? type ^ 0xff : 0,
			};

			pdu = (struct bssmap_le_pdu){
				.msg_type = BSSMAP_LE_MSGT_PERFORM_LOC_ABORT,
				.perform_loc_abort = cause,
			};
			encode(&pdu);
			pdu = (struct bssmap_le_pdu){
				.msg_type = BSSMAP_LE_MSGT_PERFORM_LOC_RESP,
				.perform_loc_resp.lcs_cause = cause,
			};
			encode(&pdu);
		}
		/* Every first octet of an area, also with a cause. */
		pdu = (struct bssmap_le_pdu){
			.msg_type = BSSMAP_LE_MSGT_PERFORM_LOC_RESP,
			.perform_loc_resp.location_estimate_present = true,
		};
		memset(&pdu.perform_loc_resp.location_estimate, 0x5a,
		       sizeof(pdu.perform_loc_resp.location_estimate));
		*(uint8_t *)&pdu.perform_loc_resp.location_estimate = type;
		encode(&pdu);
	}
	pdu.perform_loc_resp.lcs_cause.present = true;
	*(uint8_t *)&pdu.perform_loc_resp.location_estimate = 0x10;
	encode(&pdu);
	/* A cause that isn't present is sent all the same in an abort. */
	pdu = (struct bssmap_le_pdu){
		.msg_type = BSSMAP_LE_MSGT_PERFORM_LOC_ABORT,
		.perform_loc_abort.cause_val = LCS_CAUSE_CONGESTION,
	};
	encode(&pdu);
	for (unsigned discr = 1; discr <= 0xff; discr++) {
		pdu = (struct bssmap_le_pdu){ .msg_type = BSSMAP_LE_MSGT_RESET_ACK };
		encode_discr(discr, &pdu);
	}
}

static void decode_layout(void)
{
	struct octets msg;

	for (size_t m = 0; m < ARRAY_SIZE(messages); m++) {
		msg = message(messages[m].msg_type, messages[m].mandatory | messages[m].optional);
		for (size_t len = 0; len <= msg.len; len++) {
			struct octets cut = msg;

			cut.len = len;
			decode(&cut);
		}
		/* Every element alone, and every one but one. */
		for (unsigned i = 0; i < ARRAY_SIZE(elements); i++) {
			msg = message(messages[m].msg_type, 1 << i);
			decode(&msg);
			msg = message(messages[m].msg_type, EVERY & ~(1 << i));
			decode(&msg);
		}
	}
	for (unsigned which = 0; which <= EVERY; which++)
		if (!(which & (CAUSE | ESTIMATE | LCS_CAUSE))) {
			msg = message(BSSMAP_LE_MSGT_PERFORM_LOC_REQ, which);
			decode(&msg);
		}
	for (unsigned type = 0; type <= 0xff; type++) {
		msg = message(type, 0);
		decode(&msg);
		msg = message(type, EVERY);
		decode(&msg);
	}
	/* In reverse, and twice with other values. */
	msg = message(BSSMAP_LE_MSGT_PERFORM_LOC_REQ, 0);
	for (size_t i = ARRAY_SIZE(elements); i > 0; i--)
		add_element(&msg, &elements[i - 1]);
	decode(&msg);
	ADD(&msg, BSSMAP_LE_IEI_LOCATION_TYPE, 2, 1, 3, BSSMAP_LE_IEI_CELL_ID, 3, 2, 0, 1,
	    BSSMAP_LE_IEI_LCS_CLIENT_TYPE, 1, 0x30, BSSMAP_LE_IEI_LCS_PRIORITY, 1, 0,
	    BSSMAP_LE_IEI_LCS_QoS, 4, 0, 0, 0, 0, BSSMAP_LE_IEI_APDU, 0, 2, 1, 1);
	decode(&msg);
}

static void decode_headers(void)
{
	const struct octets tested[] = {
		message(BSSMAP_LE_MSGT_RESET, CAUSE),
		message(BSSMAP_LE_MSGT_RESET_ACK, 0),
		message(BSSMAP_LE_MSGT_PERFORM_LOC_REQ, REQUEST | IMSI),
		message(BSSMAP_LE_MSGT_PERFORM_LOC_RESP, ESTIMATE),
		message(BSSMAP_LE_MSGT_CONN_ORIENTED_INFO, APDU),
	};

	/* Without all of the header, and messages of each length up to 2 octets too many. */
	for (size_t len = 0; len < 2; len++)
		decode_raw((const uint8_t[]){ 0, 0 }, len);
	for (size_t t = 0; t < ARRAY_SIZE(tested); t++)
		for (size_t len = 0; len <= tested[t].len + 2; len++) {
			struct octets msg = tested[t];

			msg.len = len;
			decode(&msg);
		}
	for (unsigned discr = 0; discr <= 0xff; discr++) {
		const uint8_t reset[] = { discr, 4, BSSMAP_LE_MSGT_RESET, BSSMAP_LE_IEI_CAUSE, 1, 7 };

		decode_raw(reset, sizeof(reset));
	}
}

static void decode_skipped(void)
{
	static const uint8_t no_length[][2] = {
		{ BSSMAP_LE_IEI_BSS_MLAT_CAP, 1 }, { BSSMAP_LE_IEI_BTS_RX_ACC_LVL, 1 },
		{ BSSMAP_LE_IEI_MLAT_METHOD, 1 }, { BSSMAP_LE_IEI_MLAT_TA, 2 },
		{ BSSMAP_LE_IEI_MS_SYNC_ACC, 1 }, { BSSMAP_LE_IEI_RANDOM_ID_SET, 18 },
		{ BSSMAP_LE_IEI_SHORT_BSS_ID, 1 }, { BSSMAP_LE_IEI_RANDOM_ID, 2 },
		{ BSSMAP_LE_IEI_SHORT_ID, 1 }, { BSSMAP_LE_IEI_COVERAGE_CLASS, 1 },
	};
	static const uint8_t value[17] = { 0x23 };
	struct octets msg;

	for (unsigned iei = 0; iei <= 0xff; iei++) {
		msg = message(BSSMAP_LE_MSGT_PERFORM_LOC_REQ, REQUEST);
		ADD(&msg, iei);
		decode(&msg);
		msg = message(BSSMAP_LE_MSGT_PERFORM_LOC_REQ, REQUEST);
		if (!add_skipped(&msg, iei))
			continue;
		decode(&msg);
		msg = message(BSSMAP_LE_MSGT_CONN_ORIENTED_INFO, 0);
		add_skipped(&msg, iei);
		add_element(&msg, &elements[6]);
		decode(&msg);
	}
	/* The elements without a length octet, which C reads with one. */
	for (size_t i = 0; i < ARRAY_SIZE(no_length); i++)
		for (unsigned octet = 0; octet <= 0xff; octet++) {
			msg = message(BSSMAP_LE_MSGT_CONN_ORIENTED_INFO, APDU);
			ADD(&msg, no_length[i][0], octet);
			add(&msg, value, no_length[i][1] - 1);
			decode(&msg);
		}
	/* What a BSC sends for multilateration (9.8): the reserved protocol, and no message. */
	msg = message(BSSMAP_LE_MSGT_CONN_ORIENTED_INFO, 0);
	ADD(&msg, BSSMAP_LE_IEI_APDU, 0, 1, BSSMAP_LE_APDU_PROT_RESERVED,
	    BSSMAP_LE_IEI_CELL_ID, 5, 1, 0, 0x17, 0, 0x2a, BSSMAP_LE_IEI_MLAT_TA, 1, 0x23,
	    BSSMAP_LE_IEI_BTS_RX_ACC_LVL, 3, BSSMAP_LE_IEI_SHORT_ID, 7);
	decode(&msg);
}

/* A request, reset, response or abort with this element. */
static void decode_with(uint8_t iei, const void *value, size_t len)
{
	uint8_t type = BSSMAP_LE_MSGT_PERFORM_LOC_REQ;
	unsigned which = REQUEST;
	struct octets msg;

	switch (iei) {
	case BSSMAP_LE_IEI_CAUSE:
		type = BSSMAP_LE_MSGT_RESET;
		which = 0;
		break;
	case BSSMAP_LE_IEI_LCS_CAUSE:
		type = BSSMAP_LE_MSGT_PERFORM_LOC_ABORT;
		which = 0;
		break;
	case BSSMAP_LE_IEI_GEO_LOCATION:
		type = BSSMAP_LE_MSGT_PERFORM_LOC_RESP;
		which = 0;
		break;
	case BSSMAP_LE_IEI_LOCATION_TYPE:
		which = CELL_ID;
		break;
	case BSSMAP_LE_IEI_CELL_ID:
		which = LOCATION_TYPE;
		break;
	default:
		break;
	}
	msg = message(type, which);
	add_tlv(&msg, iei, value, len);
	decode(&msg);
	if (iei == BSSMAP_LE_IEI_LCS_CAUSE) {
		msg.data[0] = BSSMAP_LE_MSGT_PERFORM_LOC_RESP;
		decode(&msg);
	}
}

static void decode_apdu(const void *value, size_t len)
{
	struct octets msg = message(BSSMAP_LE_MSGT_CONN_ORIENTED_INFO, 0);

	ADD(&msg, BSSMAP_LE_IEI_APDU, len >> 8, len & 0xff);
	add(&msg, value, len);
	decode(&msg);
}

static void decode_values(void)
{
	static const uint8_t client[] = { 0x20, 0xff, 0xff }, priority[] = { 1, 0xff, 0xff },
		qos[] = { 0x01, 0x92, 0x85, 0x40, 0xff, 0xff };
	static const uint8_t bsslap[] = {
		BSSLAP_MSGT_TA_REQUEST, BSSLAP_MSGT_TA_RESPONSE, BSSLAP_MSGT_REJECT,
		BSSLAP_MSGT_RESET, BSSLAP_MSGT_ABORT, BSSLAP_MSGT_TA_LAYER3,
	};

	for (unsigned octet = 0; octet <= 0xff; octet++) {
		uint8_t value[96] = { octet, octet ^ 0xff, 0x33 };

		for (size_t len = 1; len <= 3; len++) {
			decode_with(BSSMAP_LE_IEI_CAUSE, value, len);
			decode_with(BSSMAP_LE_IEI_LCS_CAUSE, value, len);
		}
		decode_with(BSSMAP_LE_IEI_LCS_CLIENT_TYPE, value, 1);
		decode_with(BSSMAP_LE_IEI_LCS_PRIORITY, value, 1);
		decode_with(BSSMAP_LE_IEI_LOCATION_TYPE, value, 1);
		value[1] = 3;
		decode_with(BSSMAP_LE_IEI_LOCATION_TYPE, value, 2);
		value[0] = 1;
		value[1] = octet;
		decode_with(BSSMAP_LE_IEI_LOCATION_TYPE, value, 2);
		for (unsigned i = 0; i < 4; i++) {
			memcpy(value, qos, 4);
			value[i] = octet;
			decode_with(BSSMAP_LE_IEI_LCS_QoS, value, 4);
		}
		value[0] = octet;
		value[1] = BSSLAP_MSGT_TA_REQUEST;
		decode_apdu(value, 2);
		value[0] = BSSMAP_LE_APDU_PROT_BSSLAP;
		value[1] = octet;
		decode_apdu(value, 2);
	}
	decode_with(BSSMAP_LE_IEI_CAUSE, NULL, 0);
	decode_with(BSSMAP_LE_IEI_LCS_CAUSE, NULL, 0);
	decode_with(BSSMAP_LE_IEI_LOCATION_TYPE, NULL, 0);
	decode_with(BSSMAP_LE_IEI_LOCATION_TYPE, (const uint8_t[]){ 1, 3, 0xff }, 3);
	decode_with(BSSMAP_LE_IEI_LOCATION_TYPE, (const uint8_t[]){ 0, 0, 0 }, 3);
	for (size_t len = 0; len <= sizeof(client); len++)
		decode_with(BSSMAP_LE_IEI_LCS_CLIENT_TYPE, client, len);
	for (size_t len = 0; len <= sizeof(priority); len++)
		decode_with(BSSMAP_LE_IEI_LCS_PRIORITY, priority, len);
	for (size_t len = 0; len <= sizeof(qos); len++)
		decode_with(BSSMAP_LE_IEI_LCS_QoS, qos, len);

	/* Every kind of cell in elements of up to 11 octets. */
	for (unsigned discr = 0; discr <= 15; discr++) {
		const uint8_t value[] = { discr, 0x62, 0xf2, 0x24, 0x12, 0x34, 0x56, 0x78, 1, 2, 3 };

		for (size_t len = 0; len <= sizeof(value); len++)
			decode_with(BSSMAP_LE_IEI_CELL_ID, value, len);
	}

	/* Every type of identity with 0 to 18 digits, and with digits and fillers that are wrong. */
	for (unsigned first = 0; first <= 15; first++) {
		uint8_t value[10] = { 0x10 | first, 0x32, 0x54, 0x76, 0x98, 0x10, 0x32, 0x54, 0x76, 0x98 };

		for (size_t len = 0; len <= sizeof(value); len++) {
			uint8_t last = len ? value[len - 1] : 0;

			decode_with(BSSMAP_LE_IEI_IMSI, value, len);
			decode_with(BSSMAP_LE_IEI_IMEI, value, len);
			if (len < 2)
				continue;
			value[len - 1] |= 0xf0;
			decode_with(BSSMAP_LE_IEI_IMSI, value, len);
			decode_with(BSSMAP_LE_IEI_IMEI, value, len);
			value[len - 1] = last;
		}
		value[2] = 0xa4;
		decode_with(BSSMAP_LE_IEI_IMSI, value, 8);
		decode_with(BSSMAP_LE_IEI_IMEI, value, 8);
		value[0] |= 0xf0;
		value[2] = 0x54;
		decode_with(BSSMAP_LE_IEI_IMSI, value, 5);
		decode_with(BSSMAP_LE_IEI_IMSI, value, 8);
	}

	/* Every shape at every length up to 20, and polygons. */
	for (unsigned shape = 0; shape <= 15; shape++) {
		uint8_t value[96];

		memset(value, 0x5a, sizeof(value));
		value[0] = shape << 4 | 3;
		for (size_t len = 0; len <= 20; len++)
			decode_with(BSSMAP_LE_IEI_GEO_LOCATION, value, len);
		value[0] = 0x50 | shape;
		for (size_t extra = 0; extra <= 1; extra++)
			decode_with(BSSMAP_LE_IEI_GEO_LOCATION, value, 1 + 6 * shape + extra);
	}

	decode_apdu(NULL, 0);
	for (size_t i = 0; i < ARRAY_SIZE(bsslap); i++) {
		const struct bsslap_pdu pdu = apdu(bsslap[i]);
		struct msgb *msg = msgb_alloc(64, "apdu");

		msgb_put_u8(msg, BSSMAP_LE_APDU_PROT_BSSLAP);
		CHECK(osmo_bsslap_enc(msg, &pdu) > 0);
		for (size_t len = 1; len <= msg->len; len++)
			decode_apdu(msg->data, len);
		/* The elements that osmo_bsslap_dec() misreads. */
		msgb_put_u8(msg, BSSLAP_IEI_TFI);
		msgb_put_u8(msg, 5);
		decode_apdu(msg->data, msg->len);
		msgb_free(msg);
	}
}

static void no_l2_header(void)
{
	struct msgb *msg = received((const uint8_t[]){ 0, 1, BSSMAP_LE_MSGT_RESET_ACK }, 3);
	struct osmo_bssap_le_err *err = NULL;
	struct bssap_le_pdu out;

	msg->l2h = NULL;
	CHECK(osmo_bssap_le_dec(&out, &err, NULL, msg) == -22);
	CHECK(!strcmp(err->logmsg, "Error decoding BSSAP-LE: missing msgb_l2() pointer"));
	talloc_free(err);
	msgb_free(msg);
}

int main(void)
{
	printf("{\"schema\":\"bssmap-le-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	names();
	message_types();
	encode_requests();
	encode_others();
	decode_layout();
	decode_headers();
	decode_skipped();
	decode_values();
	no_l2_header();
	return EXIT_SUCCESS;
}
