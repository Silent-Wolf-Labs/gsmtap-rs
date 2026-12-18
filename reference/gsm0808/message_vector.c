/*
 * Reference harness for libosmogsm's builders of the BSSMAP messages about a connection
 * (3GPP TS 48.008 3.2.1) and of DTAP: complete layer 3, reset, clear, cipher mode, classmark,
 * SAPI "n" reject, assignment, paging, LCLS control and common ID.
 *
 * Calls the API directly and writes NDJSON: a metadata line, then one section per builder.
 * A record has the builder's arguments, all as strings and "-" for a null pointer, then the
 * message with the offsets of l3h and l4h from its start, or "-" if unset. The message is
 * "-" where C returns NULL. Arguments that are structs are the value of the element C's own
 * encoder makes of them; channel_vector.c and cell_id_vector.c cover those. "!" is a codec
 * of unknown type or an LCLS struct with a network ID too short to encode.
 *
 * The argument is upstream's gsm0808_test.ok. Upstream's gsm0808_test.c is included whole,
 * so its own tests of these builders run here, and the run fails unless what they print is
 * in that file byte for byte.
 *
 * A message over C's 512 octets of room aborts in msgb_put(), as OSMO_ASSERT() does for an
 * IMSI over 32 characters, so there is no record of those.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#define _GNU_SOURCE
/* From the checkout's tests, for its static test functions. */
#define main upstream_main
#include <gsm0808_test.c>
#undef main

/* The deprecated paging builder is recorded too. */
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <osmocom/core/msgb.h>
#include <osmocom/core/utils.h>

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"

static void fail(const char *what)
{
	fprintf(stderr, "reference expectation failed: %s\n", what);
	exit(EXIT_FAILURE);
}

#define CHECK(condition) do { if (!(condition)) fail(#condition); } while (0)

/* ---- Records ---- */

static void start(const char *kind)
{
	printf("{\"kind\":\"%s\"", kind);
}

static void hex_arg(const char *key, const void *data, size_t length)
{
	printf(",\"%s\":\"", key);
	if (!data)
		printf("-");
	for (size_t i = 0; data && i < length; i++)
		printf("%02x", ((const uint8_t *)data)[i]);
	printf("\"");
}

static void text_arg(const char *key, const char *text)
{
	printf(",\"%s\":\"%s\"", key, text);
}

static void number_arg(const char *key, unsigned value)
{
	printf(",\"%s\":\"%u\"", key, value);
}

static void offset(const char *key, const struct msgb *msg, const uint8_t *layer)
{
	if (layer)
		printf(",\"%s\":\"%td\"", key, layer - msg->data);
	else
		text_arg(key, "-");
}

static void finish(struct msgb *msg)
{
	if (msg) {
		offset("l3", msg, msg->l3h);
		offset("l4", msg, msg->l4h);
		hex_arg("out", msg->data, msg->len);
		msgb_free(msg);
	} else {
		text_arg("l3", "-");
		text_arg("l4", "-");
		text_arg("out", "-");
	}
	printf("}\n");
}

/* ---- Arguments ---- */

static uint8_t pattern[512];

static struct msgb *l3_msg(size_t length)
{
	struct msgb *msg = msgb_alloc_headroom(1024, 128, "l3");

	CHECK(msg);
	msg->l3h = msg->data;
	memcpy(msgb_put(msg, length), pattern, length);
	return msg;
}

/* The value of the one element in msg. */
static void element_arg(const char *key, struct msgb *msg, int rc)
{
	CHECK(rc >= 2 && msg->len == rc);
	hex_arg(key, msg->data + 2, rc - 2);
	msgb_free(msg);
}

static const struct gsm0808_speech_codec bad_codec = { .fi = true, .type = 5 };

static void codec_arg(const struct gsm0808_speech_codec *sc)
{
	struct msgb *msg;

	if (!sc || sc->type == bad_codec.type) {
		text_arg("codec", sc ? "!" : "-");
		return;
	}
	msg = msgb_alloc(512, "arg");
	element_arg("codec", msg, gsm0808_enc_speech_codec2(msg, sc));
}

static void codecs_arg(const struct gsm0808_speech_codec_list *scl)
{
	struct msgb *msg;

	if (!scl || (scl->len && scl->codec[0].type == bad_codec.type)) {
		text_arg("codecs", scl ? "!" : "-");
		return;
	}
	msg = msgb_alloc(512, "arg");
	element_arg("codecs", msg, gsm0808_enc_speech_codec_list2(msg, scl));
}

static void address_arg(const struct sockaddr_storage *ss)
{
	struct msgb *msg;

	if (!ss) {
		text_arg("address", "-");
		return;
	}
	msg = msgb_alloc(512, "arg");
	element_arg("address", msg, gsm0808_enc_aoip_trasp_addr(msg, ss));
}

static void plmn_arg(const char *key, const struct osmo_plmn_id *plmn)
{
	if (plmn)
		printf(",\"%s\":\"%u.%u.%d\"", key, plmn->mcc, plmn->mnc, plmn->mnc_3_digits);
	else
		text_arg(key, "-");
}

static struct gsm0808_speech_codec_list codecs(unsigned amr, unsigned plain)
{
	struct gsm0808_speech_codec_list scl = { .len = amr + plain };

	for (unsigned i = 0; i < scl.len; i++) {
		scl.codec[i].fi = true;
		scl.codec[i].type = i < amr ? GSM0808_SCT_FR3 : GSM0808_SCT_FR2;
		scl.codec[i].cfg = i < amr ? 0x57ff : 0;
	}
	return scl;
}

static struct sockaddr_storage address(int family)
{
	struct sockaddr_storage ss = {};
	struct sockaddr_in *sin = (struct sockaddr_in *)&ss;
	struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&ss;

	ss.ss_family = family;
	if (family == AF_INET) {
		memcpy(&sin->sin_addr, pattern, 4);
		sin->sin_port = htons(4002);
	} else {
		memcpy(&sin6->sin6_addr, pattern, 16);
		sin6->sin6_port = htons(4002);
	}
	return ss;
}

/* ---- Complete layer 3 ---- */

static void complete_layer3(size_t length, const struct osmo_cell_global_id *cell,
			    const struct gsm0808_speech_codec_list *scl)
{
	struct msgb *l3 = l3_msg(length);

	start("complete_layer3");
	hex_arg("message", l3->l3h, length);
	printf(",\"cell\":\"%u.%u.%d.%u.%u\"", cell->lai.plmn.mcc, cell->lai.plmn.mnc,
	       cell->lai.plmn.mnc_3_digits, cell->lai.lac, cell->cell_identity);
	codecs_arg(scl);
	finish(gsm0808_create_layer3_2(l3, cell, scl));
	msgb_free(l3);
}

static void sweep_complete_layer3(void)
{
	static const struct osmo_cell_global_id cells[] = {
		{ .lai = { .plmn = { .mcc = 310, .mnc = 410, .mnc_3_digits = true }, .lac = 0x1234 },
		  .cell_identity = 0xfedc },
		{ .lai = { .plmn = { .mcc = 1, .mnc = 1 }, .lac = 1 }, .cell_identity = 0 },
		{ .lai = { .plmn = { .mcc = 999, .mnc = 7, .mnc_3_digits = true }, .lac = 0xfffe },
		  .cell_identity = 0xffff },
	};
	const struct gsm0808_speech_codec_list empty = codecs(0, 0), two = codecs(1, 1);
	struct gsm0808_speech_codec_list bad = { .codec = { bad_codec }, .len = 1 };

	for (size_t i = 0; i < ARRAY_SIZE(cells); i++)
		complete_layer3(20, &cells[i], NULL);
	for (size_t length = 0; length <= 300; length += length < 4 || length >= 236 ? 1 : 29)
		complete_layer3(length, &cells[0], NULL);
	complete_layer3(20, &cells[0], &empty);
	complete_layer3(20, &cells[0], &two);
	complete_layer3(20, &cells[0], &bad);
	complete_layer3(239, &cells[0], &two);
}

/* ---- Messages with a cause or nothing ---- */

static void cause_message(const char *kind, struct msgb *(*create)(uint8_t), unsigned cause)
{
	start(kind);
	number_arg("cause", cause);
	finish(create(cause));
}

static struct msgb *cipher_reject(uint8_t cause)
{
	return gsm0808_create_cipher_reject(cause);
}

static void sweep_causes(void)
{
	static struct {
		const char *kind;
		struct msgb *(*create)(void);
	} plain[] = {
		{ "reset", gsm0808_create_reset },
		{ "reset_ack", gsm0808_create_reset_ack },
		{ "clear_complete", gsm0808_create_clear_complete },
		{ "classmark_request", gsm0808_create_classmark_request },
	};

	for (size_t i = 0; i < ARRAY_SIZE(plain); i++) {
		start(plain[i].kind);
		finish(plain[i].create());
	}
	for (unsigned cause = 0; cause <= 0xff; cause++)
		cause_message("clear_request", gsm0808_create_clear_rqst, cause);
	for (unsigned cause = 0; cause <= 0xff; cause++)
		cause_message("clear_command_old", gsm0808_create_clear_command, cause);
	for (unsigned cause = 0; cause <= 0xff; cause++)
		for (unsigned csfb = 0; csfb <= 1; csfb++) {
			start("clear_command");
			number_arg("cause", cause);
			number_arg("csfb", csfb);
			finish(gsm0808_create_clear_command2(cause, csfb));
		}
	for (unsigned cause = 0; cause <= 0xff; cause++)
		cause_message("cipher_reject", cipher_reject, cause);
	for (unsigned class = 0; class <= 7; class++)
		for (unsigned ext = 0; ext <= 0xff; ext += 17) {
			start("cipher_reject_ext");
			number_arg("class", class);
			number_arg("extension", ext);
			finish(gsm0808_create_cipher_reject_ext(class, ext));
		}
	for (unsigned link_id = 0; link_id <= 0xff; link_id++) {
		static const uint16_t causes[] = { 0x25, 0x8041 };

		start("sapi_reject");
		number_arg("link_id", link_id);
		number_arg("cause", causes[link_id & 1]);
		finish(gsm0808_create_sapi_reject_cause(link_id, causes[link_id & 1]));
	}
}

/* ---- Cipher mode ---- */

static void cipher_command(uint8_t algorithms, size_t key_len, const uint8_t *mode, const uint8_t *kc128)
{
	struct gsm0808_cipher_mode_command cmc = {
		.cipher_response_mode_present = mode, .cipher_response_mode = mode ? *mode : 0,
		.kc128_present = kc128,
	};
	struct msgb *msg = msgb_alloc(512, "arg");
	struct msgb *other;

	for (unsigned i = 0; i < 8; i++)
		if (algorithms & (1 << i))
			cmc.ei.perm_algo[cmc.ei.perm_algo_len++] = i + 1;
	cmc.ei.key_len = key_len;
	memcpy(cmc.ei.key, pattern, key_len);
	if (kc128)
		memcpy(cmc.kc128, kc128, 16);
	start("cipher_command");
	element_arg("encryption", msg, gsm0808_enc_encrypt_info(msg, &cmc.ei));
	hex_arg("mode", mode, 1);
	hex_arg("kc128", kc128, 16);
	msg = gsm0808_create_cipher2(&cmc);
	if (!kc128) {
		/* The older builder differs only in having no Kc128. */
		other = gsm0808_create_cipher(&cmc.ei, mode);
		CHECK(other->len == msg->len && !memcmp(other->data, msg->data, msg->len));
		msgb_free(other);
	}
	finish(msg);
}

static void cipher_complete(int length, unsigned algorithm)
{
	struct msgb *l3 = length < 0 ? NULL : l3_msg(length);

	start("cipher_complete");
	hex_arg("message", l3 ? l3->l3h : NULL, l3 ? l3->len : 0);
	number_arg("algorithm", algorithm);
	finish(gsm0808_create_cipher_complete(l3, algorithm));
	if (l3)
		msgb_free(l3);
}

static void sweep_cipher(void)
{
	static const uint8_t modes[] = { 0, 1, 2, 0xff };

	for (size_t i = 0; i <= ARRAY_SIZE(modes); i++)
		for (unsigned kc = 0; kc <= 1; kc++) {
			const uint8_t *mode = i < ARRAY_SIZE(modes) ? &modes[i] : NULL;

			cipher_command(0x0b, 8, mode, kc ? pattern + 32 : NULL);
			cipher_command(0x10, 0, mode, kc ? pattern + 32 : NULL);
		}
	cipher_command(0x02, 252, NULL, NULL);
	cipher_command(0, 0, NULL, NULL);
	for (unsigned algorithm = 0; algorithm <= 0xff; algorithm++)
		cipher_complete(-1, algorithm);
	for (int length = 0; length <= 260; length += length < 14 || length >= 246 ? 1 : 29)
		cipher_complete(length, 4);
	cipher_complete(12, 0);
}

/* ---- Classmark ---- */

static void classmark_update(size_t cm2_len, int cm3_len)
{
	const uint8_t *cm3 = cm3_len < 0 ? NULL : pattern + 8;

	start("classmark_update");
	hex_arg("classmark2", pattern, cm2_len);
	hex_arg("classmark3", cm3, cm3_len);
	finish(gsm0808_create_classmark_update(pattern, cm2_len, cm3, cm3_len));
}

static void sweep_classmark(void)
{
	static const int cm3_lens[] = { -1, 0, 1, 12, 14, 32, 33, 247, 248, 249, 255 };

	for (size_t cm2_len = 0; cm2_len <= 4; cm2_len++)
		for (size_t i = 0; i < ARRAY_SIZE(cm3_lens); i++)
			classmark_update(cm2_len, cm3_lens[i]);
}

/* ---- LCLS ---- */

static void sweep_lcls(void)
{
	static const uint8_t values[] = { 0, 1, 2, 3, 4, 5, 6, 0x0f, 0xff };

	for (size_t i = 0; i < ARRAY_SIZE(values); i++)
		for (size_t j = 0; j < ARRAY_SIZE(values); j++) {
			start("lcls_control");
			number_arg("config", values[i]);
			number_arg("control", values[j]);
			finish(gsm0808_create_lcls_conn_ctrl(values[i], values[j]));
		}
	for (size_t i = 0; i < ARRAY_SIZE(values); i++) {
		start("lcls_control_ack");
		number_arg("status", values[i]);
		finish(gsm0808_create_lcls_conn_ctrl_ack(values[i]));
	}
	for (size_t i = 0; i < ARRAY_SIZE(values); i++)
		for (unsigned break_req = 0; break_req <= 1; break_req++) {
			start("lcls_notification");
			number_arg("status", values[i]);
			number_arg("break", break_req);
			finish(gsm0808_create_lcls_notification(values[i], break_req));
		}
}

/* ---- Assignment ---- */

static void assignment_request(const struct gsm0808_channel_type *ct, const uint16_t *cic,
			       const struct sockaddr_storage *ss,
			       const struct gsm0808_speech_codec_list *scl, const uint32_t *ci,
			       const uint8_t *kc, const struct osmo_lcls *lcls)
{
	struct msgb *msg = msgb_alloc(512, "arg");
	struct msgb *other;

	start("assignment_request");
	element_arg("channel_type", msg, gsm0808_enc_channel_type(msg, ct));
	if (cic)
		number_arg("cic", *cic);
	else
		text_arg("cic", "-");
	address_arg(ss);
	codecs_arg(scl);
	if (ci)
		number_arg("call_id", *ci);
	else
		text_arg("call_id", "-");
	hex_arg("kc128", kc, 16);
	if (lcls && lcls->gcr_available && lcls->gcr.net_len < 3) {
		text_arg("lcls", "!");
	} else if (lcls) {
		msg = msgb_alloc(512, "arg");
		gsm0808_enc_lcls(msg, lcls);
		hex_arg("lcls", msg->data, msg->len);
		msgb_free(msg);
	} else {
		text_arg("lcls", "-");
	}
	msg = gsm0808_create_ass2(ct, cic, ss, scl, ci, kc, lcls);
	if (msg && !kc && !lcls) {
		other = gsm0808_create_ass(ct, cic, ss, scl, ci);
		CHECK(other->len == msg->len && !memcmp(other->data, msg->data, msg->len));
		msgb_free(other);
	}
	finish(msg);
}

static void sweep_assignment_request(void)
{
	static const struct gsm0808_channel_type types[] = {
		{ .ch_indctr = GSM0808_CHAN_SPEECH, .ch_rate_type = GSM0808_SPEECH_HALF_PREF,
		  .perm_spch = { GSM0808_PERM_HR3, GSM0808_PERM_FR3 }, .perm_spch_len = 2 },
		{ .ch_indctr = GSM0808_CHAN_DATA, .ch_rate_type = GSM0808_DATA_FULL_BM,
		  .data_rate = 0x10, .data_rate_allowed_is_set = true, .data_rate_allowed = 0x0a },
		{ .ch_indctr = GSM0808_CHAN_SIGN, .ch_rate_type = GSM0808_SIGN_ANY },
	};
	static const uint16_t cics[] = { 0x0123, 0, 0xffff };
	const uint32_t ci = 0x01020304;
	struct osmo_lcls lcls = {
		.config = GSM0808_LCLS_CFG_BOTH_WAY_AND_BICAST_UL, .control = GSM0808_LCLS_CSC_CONNECT,
		.gcr = { .net_len = 4, .net = { 1, 2, 3, 4 }, .node = 0xfeed, .cr = { 5, 6, 7, 8, 9 } },
		.gcr_available = true, .corr_needed = false,
	};
	const struct gsm0808_speech_codec_list some = codecs(1, 1);
	struct gsm0808_speech_codec_list bad = { .codec = { bad_codec }, .len = 1 };

	for (size_t i = 0; i < ARRAY_SIZE(types); i++)
		for (unsigned mask = 0; mask < 64; mask++) {
			struct sockaddr_storage ss = address(i & 1 ? AF_INET6 : AF_INET);

			assignment_request(&types[i], mask & 1 ? &cics[i] : NULL, mask & 2 ? &ss : NULL,
					   mask & 4 ? &some : NULL, mask & 8 ? &ci : NULL,
					   mask & 16 ? pattern : NULL, mask & 32 ? &lcls : NULL);
		}
	assignment_request(&types[0], NULL, NULL, &bad, NULL, NULL, NULL);
	/* 8 octets before the codecs. */
	for (unsigned plain = 244; plain <= 250; plain++) {
		const struct gsm0808_speech_codec_list scl = codecs(0, plain);

		assignment_request(&types[0], NULL, NULL, &scl, NULL, NULL, NULL);
	}
	lcls.gcr.net_len = 2;
	assignment_request(&types[0], NULL, NULL, NULL, NULL, NULL, &lcls);
}

static void assignment_complete(uint8_t rr_cause, uint8_t channel, uint8_t algorithm, uint8_t speech,
				const struct sockaddr_storage *ss, const struct gsm0808_speech_codec *sc,
				const struct gsm0808_speech_codec_list *scl, uint8_t status)
{
	struct msgb *msg, *other;

	start("assignment_complete");
	hex_arg("rr_cause", &rr_cause, 1);
	number_arg("channel", channel);
	number_arg("algorithm", algorithm);
	number_arg("speech", speech);
	address_arg(ss);
	codec_arg(sc);
	codecs_arg(scl);
	number_arg("status", status);
	msg = gsm0808_create_ass_compl2(rr_cause, channel, algorithm, speech, ss, sc, scl, status);
	if (msg && status == 0xff) {
		other = gsm0808_create_ass_compl(rr_cause, channel, algorithm, speech, ss, sc, scl);
		CHECK(other->len == msg->len && !memcmp(other->data, msg->data, msg->len));
		msgb_free(other);
	}
	if (msg && status == 0xff && !ss && !sc && !scl) {
		other = gsm0808_create_assignment_completed(rr_cause, channel, algorithm, speech);
		CHECK(other->len == msg->len && !memcmp(other->data, msg->data, msg->len));
		msgb_free(other);
	}
	finish(msg);
}

static void sweep_assignment_result(void)
{
	const struct gsm0808_speech_codec sc = { .fi = true, .type = GSM0808_SCT_HR3, .cfg = 0x0002 };
	const struct gsm0808_speech_codec_list some = codecs(1, 1), many = codecs(0, 250);
	struct gsm0808_speech_codec_list bad = { .codec = { bad_codec }, .len = 1 };
	static const uint8_t rr_causes[] = { 0, 0x65, 0xff };

	for (unsigned mask = 0; mask < 64; mask++) {
		struct sockaddr_storage ss = address(mask & 1 ? AF_INET6 : AF_INET);

		assignment_complete(mask, 0x98, mask & 1 ? 4 : 0, mask & 2 ? 0x25 : 0, mask & 4 ? &ss : NULL,
				    mask & 8 ? &sc : NULL, mask & 16 ? &some : NULL, mask & 32 ? 4 : 0xff);
	}
	assignment_complete(0, 0, 0, 0, NULL, NULL, NULL, 0xff);
	assignment_complete(0, 0x98, 0, 0, NULL, &bad_codec, NULL, 0xff);
	assignment_complete(0, 0x98, 0, 0, NULL, NULL, &bad, 0xff);
	assignment_complete(0, 0x98, 0, 0, NULL, NULL, &many, 0xff);

	for (unsigned cause = 0; cause <= 0xff; cause++)
		for (size_t i = 0; i <= ARRAY_SIZE(rr_causes); i += cause == 0x21 ? 1 : 3) {
			const uint8_t *rr_cause = i < ARRAY_SIZE(rr_causes) ? &rr_causes[i] : NULL;
			const struct gsm0808_speech_codec_list *lists[] = { NULL, &some, &bad, &many };

			for (size_t j = 0; j < (cause == 0x21 ? ARRAY_SIZE(lists) : 1); j++) {
				struct msgb *msg = gsm0808_create_ass_fail(cause, rr_cause, lists[j]);

				if (!lists[j]) {
					uint8_t copy = rr_cause ? *rr_cause : 0;
					struct msgb *other =
						gsm0808_create_assignment_failure(cause, rr_cause ? &copy : NULL);

					CHECK(other->len == msg->len &&
					      !memcmp(other->data, msg->data, msg->len));
					msgb_free(other);
				}
				start("assignment_failure");
				number_arg("cause", cause);
				hex_arg("rr_cause", rr_cause, 1);
				codecs_arg(lists[j]);
				finish(msg);
			}
		}
}

/* ---- Paging and common ID ---- */

static const char *const imsis[] = {
	"", "0", "00101", "001010", "0010101", "00101012345678", "001010123456789",
	"0010101234567890", "00101012345678901", "00101012345678901234567890123456",
	"00101012345678x", "00101012345678a", "00101 123456789", "310410123456789",
};

static void paging(const char *imsi, const uint32_t *tmsi, const struct gsm0808_cell_id_list2 *cil,
		   const uint8_t *needed)
{
	struct msgb *msg = msgb_alloc(2048, "arg");

	start("paging");
	text_arg("imsi", imsi);
	if (tmsi)
		number_arg("tmsi", *tmsi);
	else
		text_arg("tmsi", "-");
	/* The length octet, and so the result, can wrap (cell_id_vector.c). */
	gsm0808_enc_cell_id_list2(msg, cil);
	hex_arg("cells", msg->data + 2, msg->len - 2);
	msgb_free(msg);
	hex_arg("needed", needed, 1);
	finish(gsm0808_create_paging2(imsi, tmsi, cil, needed));
}

static struct gsm0808_cell_id_list2 cell_list(enum CELL_IDENT discr, unsigned len)
{
	struct gsm0808_cell_id_list2 cil = { .id_discr = discr, .id_list_len = len };

	for (unsigned i = 0; i < len; i++) {
		struct osmo_location_area_id lai = {
			.plmn = { .mcc = 310, .mnc = 41, .mnc_3_digits = true }, .lac = 0x1200 + i,
		};

		switch (discr) {
		case CELL_IDENT_WHOLE_GLOBAL:
			cil.id_list[i].global.lai = lai;
			cil.id_list[i].global.cell_identity = i;
			break;
		case CELL_IDENT_LAC_AND_CI:
			cil.id_list[i].lac_and_ci.lac = lai.lac;
			cil.id_list[i].lac_and_ci.ci = i;
			break;
		case CELL_IDENT_CI:
			cil.id_list[i].ci = i;
			break;
		case CELL_IDENT_LAI_AND_LAC:
			cil.id_list[i].lai_and_lac = lai;
			break;
		case CELL_IDENT_LAC:
			cil.id_list[i].lac = lai.lac;
			break;
		default:
			break;
		}
	}
	return cil;
}

static void sweep_paging(void)
{
	static const enum CELL_IDENT kinds[] = {
		CELL_IDENT_WHOLE_GLOBAL, CELL_IDENT_LAC_AND_CI, CELL_IDENT_CI, CELL_IDENT_LAI_AND_LAC,
		CELL_IDENT_LAC, CELL_IDENT_BSS,
	};
	const uint32_t tmsi = 0x12345678;
	struct gsm0808_cell_id_list2 cil = cell_list(CELL_IDENT_LAC, 1);

	for (size_t i = 0; i < ARRAY_SIZE(imsis); i++)
		paging(imsis[i], NULL, &cil, NULL);
	for (unsigned needed = 0; needed <= 0xff; needed++) {
		const uint8_t octet = needed;

		paging("001010123456789", &tmsi, &cil, &octet);
	}
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++)
		for (unsigned len = 0; len <= 3; len++) {
			cil = cell_list(kinds[i], kinds[i] == CELL_IDENT_BSS ? 0 : len);
			paging("001010123456789", &tmsi, &cil, NULL);
		}
	/* 13 octets around the LACs, so 121 of them are the most. */
	for (unsigned len = 119; len <= 127; len++) {
		cil = cell_list(CELL_IDENT_LAC, len);
		paging("001010123456789", NULL, &cil, NULL);
	}
	for (unsigned len = 0; len <= 8; len++) {
		struct gsm0808_cell_id_list old = { .id_discr = CELL_IDENT_LAC, .id_list_len = len };

		start("paging_old");
		printf(",\"lacs\":\"");
		for (unsigned i = 0; i < len; i++) {
			old.id_list_lac[i] = 0x1200 + i;
			printf("%04x", old.id_list_lac[i]);
		}
		printf("\"");
		finish(gsm0808_create_paging("001010123456789", NULL, &old, NULL));
	}
}

static void common_id(const char *imsi, const struct osmo_plmn_id *selected, const struct osmo_plmn_id *last)
{
	start("common_id");
	text_arg("imsi", imsi);
	plmn_arg("selected", selected);
	plmn_arg("last_eutran", last);
	finish(gsm0808_create_common_id(imsi, selected, last));
}

static void sweep_common_id(void)
{
	static const struct osmo_plmn_id a = { .mcc = 310, .mnc = 410, .mnc_3_digits = true };
	static const struct osmo_plmn_id b = { .mcc = 1, .mnc = 1 };

	for (size_t i = 0; i < ARRAY_SIZE(imsis); i++)
		common_id(imsis[i], NULL, NULL);
	common_id("001010123456789", &a, NULL);
	common_id("001010123456789", NULL, &b);
	common_id("001010123456789", &a, &b);
	common_id("00101012345678", &b, &a);
}

/* ---- DTAP ---- */

static void dtap(size_t length, uint8_t link_id)
{
	struct msgb *l3 = l3_msg(length);

	start("dtap");
	hex_arg("message", l3->l3h, length);
	number_arg("link_id", link_id);
	finish(gsm0808_create_dtap(l3, link_id));
	msgb_free(l3);
}

static void dtap_prepend(size_t length, uint8_t link_id)
{
	struct msgb *msg = l3_msg(length);

	msg->l3h = NULL;
	start("dtap_prepend");
	hex_arg("message", msg->data, length);
	number_arg("link_id", link_id);
	gsm0808_prepend_dtap_header(msg, link_id);
	finish(msg);
}

static void sweep_dtap(void (*record)(size_t, uint8_t))
{
	for (unsigned link_id = 0; link_id <= 0xff; link_id++)
		record(2, link_id);
	for (size_t length = 0; length <= 300; length += length >= 253 && length < 258 ? 1 : 23)
		record(length, 3);
}

/* ---- Upstream's tests ---- */

static void upstream_tests(void)
{
	test_create_layer3();
	test_create_layer3_aoip();
	test_create_reset();
	test_create_reset_ack();
	test_create_clear_command();
	test_create_clear_command2();
	test_create_clear_command2_csfb();
	test_create_clear_complete();
	test_create_cipher();
	test_create_cipher_complete();
	test_create_cipher_reject();
	test_create_cipher_reject_ext();
	test_create_cm_u();
	test_create_sapi_reject();
}

static void upstream_assignment_tests(void)
{
	test_create_ass();
	test_create_ass2();
	test_create_ass_compl();
	test_create_ass_compl_aoip();
	test_create_ass_fail();
	test_create_ass_fail_aoip();
	test_create_clear_rqst();
	test_create_paging();
	test_create_dtap();
	test_prepend_dtap();
}

/* Runs upstream's tests, which abort on a failure, and fails unless .ok has their output. */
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
	for (size_t i = 0; i < sizeof(pattern); i++)
		pattern[i] = i * 7 + 3;

	ok = read_file(argv[1]);
	check_upstream(upstream_tests, ok);
	check_upstream(upstream_assignment_tests, ok);
	free(ok);

	printf("{\"schema\":\"gsm0808_message-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	sweep_complete_layer3();
	sweep_causes();
	sweep_cipher();
	sweep_classmark();
	sweep_lcls();
	sweep_assignment_request();
	sweep_assignment_result();
	sweep_paging();
	sweep_common_id();
	sweep_dtap(dtap);
	sweep_dtap(dtap_prepend);
	return EXIT_SUCCESS;
}
