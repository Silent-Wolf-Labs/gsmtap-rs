/*
 * What the harnesses for BSSMAP messages share: records, and arguments with their text.
 * Include it after the headers with the functions under test.
 */

#pragma once

#include <netinet/in.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <osmocom/core/msgb.h>
#include <osmocom/core/utils.h>
#include <osmocom/gsm/gsm0808.h>
#include <osmocom/gsm/gsm0808_utils.h>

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

static void fill_pattern(void)
{
	for (size_t i = 0; i < sizeof(pattern); i++)
		pattern[i] = i * 7 + 3;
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

__attribute__((unused))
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

static const char *const imsis[] = {
	"", "0", "00101", "001010", "0010101", "00101012345678", "001010123456789",
	"0010101234567890", "00101012345678901", "00101012345678901234567890123456",
	"00101012345678x", "00101012345678a", "00101 123456789", "310410123456789",
};
