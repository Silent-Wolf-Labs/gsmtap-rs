/*
 * Reference harness for the elements of libosmogsm's BSSMAP support that describe a channel
 * (3GPP TS 48.008): AoIP transport addresses, the Osmux CID, speech codecs, the Channel
 * Type, AMR configurations, encryption, the Call Identifier and LCLS.
 *
 * Calls the API directly and writes NDJSON: a metadata line, then one section per kind of
 * record. Names are in hex. A codec is its FI, PI, PT and TF bits, type and configuration in
 * decimal with dots between them, and a list has spaces between its codecs. A message's
 * buffer holds 0x55 before an encoder runs, which shows the octets C leaves unset.
 *
 * The argument is upstream's gsm0808_test.ok. Upstream's gsm0808_test.c is included whole,
 * so its own tests of these elements run here, and the run fails unless what they print is
 * in that file byte for byte.
 *
 * C aborts in OSMO_ASSERT() for an address that isn't IPv4 or IPv6, an unknown channel
 * indicator, more than nine speech versions, allowed rates for a transparent service, and
 * algorithms outside 1 to 8, so there is no record of those.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#define _GNU_SOURCE
/* From the checkout's tests, for its static test functions. */
#define main upstream_main
#include <gsm0808_test.c>
#undef main

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <osmocom/core/msgb.h>
#include <osmocom/core/talloc.h>
#include <osmocom/core/utils.h>

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define GUARD 0x55

enum section {
	RATE_CODE, ADDR_ENCODE, ADDR_DECODE, OSMUX_DECODE, CODEC_ENCODE, CODEC_DECODE,
	CODEC_LIST_ENCODE, CODEC_LIST_DECODE, CHANNEL_ENCODE, CHANNEL_DECODE, CHANNEL_NAME,
	SPEECH_MAP, AMR_MODES, AMR_MODE_NAME, AMR_TO_CFG, AMR_FROM_CFG, ENCRYPT_ENCODE,
	ENCRYPT_DECODE, KC128_ENCODE, KC128_DECODE, CALL_ID_DECODE, LCLS_ENCODE, LCLS_DECODE,
	LCLS_DUMP, GCR_DUMP, SECTION_COUNT
};

static const char *const kind_names[SECTION_COUNT] = {
	"rate_code", "addr_encode", "addr_decode", "osmux_decode", "codec_encode", "codec_decode",
	"codec_list_encode", "codec_list_decode", "channel_encode", "channel_decode", "channel_name",
	"speech_map", "amr_modes", "amr_mode_name", "amr_to_cfg", "amr_from_cfg", "encrypt_encode",
	"encrypt_decode", "kc128_encode", "kc128_decode", "call_id_decode", "lcls_encode",
	"lcls_decode", "lcls_dump", "gcr_dump",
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

static struct msgb *new_msg(size_t size)
{
	struct msgb *msg = msgb_alloc(size, "harness");

	CHECK(msg);
	memset(msg->data, GUARD, size);
	return msg;
}

static void finish(FILE *f, int rc, struct msgb *msg)
{
	fprintf(f, ",\"rc\":%d", rc);
	hex_bytes(f, "out", msg->data, msg->len);
	fprintf(f, "}\n");
	msgb_free(msg);
}

/* ---- Codes of data rates ---- */

static void rate_codes(void)
{
#define RATE(TABLE, NAME, VALUE) \
	fprintf(start(RATE_CODE), ",\"table\":\"" TABLE "\",\"rate\":\"" NAME "\",\"code\":%u}\n", VALUE)
	RATE("transparent", "32k0", GSM0808_DATA_RATE_TRANSP_32k0);
	RATE("transparent", "28k8", GSM0808_DATA_RATE_TRANSP_28k8);
	RATE("transparent", "14k4", GSM0808_DATA_RATE_TRANSP_14k4);
	RATE("transparent", "9k6", GSM0808_DATA_RATE_TRANSP_9k6);
	RATE("transparent", "4k8", GSM0808_DATA_RATE_TRANSP_4k8);
	RATE("transparent", "2k4", GSM0808_DATA_RATE_TRANSP_2k4);
	RATE("transparent", "1k2", GSM0808_DATA_RATE_TRANSP_1k2);
	RATE("transparent", "600", GSM0808_DATA_RATE_TRANSP_600);
	RATE("transparent", "1200_75", GSM0808_DATA_RATE_TRANSP_1200_75);
	RATE("non_transparent", "12000_6000", GSM0808_DATA_RATE_NON_TRANSP_12000_6000);
	RATE("non_transparent", "43k5", GSM0808_DATA_RATE_NON_TRANSP_43k5);
	RATE("non_transparent", "29k0", GSM0808_DATA_RATE_NON_TRANSP_29k0);
	RATE("non_transparent", "14k5", GSM0808_DATA_RATE_NON_TRANSP_14k5);
	RATE("non_transparent", "12k0", GSM0808_DATA_RATE_NON_TRANSP_12k0);
	RATE("non_transparent", "6k0", GSM0808_DATA_RATE_NON_TRANSP_6k0);
	RATE("allowed", "43k5", GSM0808_DATA_RATE_NON_TRANSP_ALLOWED_43k5);
	RATE("allowed", "32k0", GSM0808_DATA_RATE_NON_TRANSP_ALLOWED_32k0);
	RATE("allowed", "29k0", GSM0808_DATA_RATE_NON_TRANSP_ALLOWED_29k0);
	RATE("allowed", "14k5", GSM0808_DATA_RATE_NON_TRANSP_ALLOWED_14k5);
	RATE("allowed", "12k0", GSM0808_DATA_RATE_NON_TRANSP_ALLOWED_12k0);
	RATE("allowed", "6k0", GSM0808_DATA_RATE_NON_TRANSP_ALLOWED_6k0);
}

/* ---- Addresses ---- */

static void address_fields(FILE *f, const struct sockaddr_storage *ss)
{
	const struct sockaddr_in *sin = (const struct sockaddr_in *)ss;
	const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)ss;

	if (ss->ss_family == AF_INET) {
		hex_bytes(f, "addr", &sin->sin_addr, 4);
		fprintf(f, ",\"port\":%u", ntohs(sin->sin_port));
	} else if (ss->ss_family == AF_INET6) {
		hex_bytes(f, "addr", &sin6->sin6_addr, 16);
		fprintf(f, ",\"port\":%u", ntohs(sin6->sin6_port));
	} else {
		fprintf(f, ",\"addr\":\"\",\"port\":0");
	}
}

static void sweep_addresses(void)
{
	static const uint16_t ports[] = { 0, 1, 255, 256, 1234, 65535 };
	static const size_t rooms[] = { 1, 2, 7, 8, 9, 19, 20, 21, 1024 };
	uint8_t bytes[32];

	for (size_t i = 0; i < sizeof(bytes); i++)
		bytes[i] = 0x20 + i;
	for (int v6 = 0; v6 <= 1; v6++) {
		struct sockaddr_storage ss = {};
		struct sockaddr_in *sin = (struct sockaddr_in *)&ss;
		struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&ss;

		for (size_t i = 0; i < ARRAY_SIZE(ports) + ARRAY_SIZE(rooms); i++) {
			bool by_port = i < ARRAY_SIZE(ports);
			size_t room = by_port ? 1024 : rooms[i - ARRAY_SIZE(ports)];
			uint16_t port = htons(by_port ? ports[i] : 0x1234);
			struct msgb *msg = new_msg(room);
			FILE *f = start(ADDR_ENCODE);

			if (v6) {
				sin6->sin6_family = AF_INET6;
				sin6->sin6_port = port;
				memcpy(&sin6->sin6_addr, bytes, 16);
			} else {
				sin->sin_family = AF_INET;
				sin->sin_port = port;
				memcpy(&sin->sin_addr, bytes, 4);
			}
			address_fields(f, &ss);
			fprintf(f, ",\"room\":%zu", room);
			finish(f, gsm0808_enc_aoip_trasp_addr(msg, &ss), msg);
		}
	}
	for (size_t len = 0; len <= 24; len++) {
		struct sockaddr_storage ss;
		FILE *f = start(ADDR_DECODE);
		int rc;
		bool kept;

		memset(&ss, GUARD, sizeof(ss));
		rc = gsm0808_dec_aoip_trasp_addr(&ss, bytes, len);
		kept = untouched(&ss, sizeof(ss));
		hex_bytes(f, "input", bytes, len);
		fprintf(f, ",\"rc\":%d,\"kept\":%d", rc, kept);
		if (kept)
			memset(&ss, 0, sizeof(ss));
		address_fields(f, &ss);
		fprintf(f, "}\n");
	}
	for (size_t len = 0; len <= 3; len++) {
		uint8_t cid = GUARD;
		int rc = gsm0808_dec_osmux_cid(&cid, bytes, len);
		FILE *f = start(OSMUX_DECODE);

		hex_bytes(f, "input", bytes, len);
		fprintf(f, ",\"rc\":%d,\"cid\":%u}\n", rc, cid);
	}
}

/* ---- Speech codecs ---- */

static const uint8_t codec_types[] = {
	GSM0808_SCT_FR1, GSM0808_SCT_HR1, GSM0808_SCT_FR2, GSM0808_SCT_FR3, GSM0808_SCT_HR3,
	GSM0808_SCT_FR5, GSM0808_SCT_HR6, GSM0808_SCT_FR4, GSM0808_SCT_HR4, GSM0808_SCT_CSD,
};

static void codec_text(FILE *f, const struct gsm0808_speech_codec *sc)
{
	fprintf(f, "%d.%d.%d.%d.%u.%u", sc->fi, sc->pi, sc->pt, sc->tf, sc->type, sc->cfg);
}

static void codec_field(FILE *f, const struct gsm0808_speech_codec *sc, unsigned count)
{
	fprintf(f, ",\"codecs\":\"");
	for (unsigned i = 0; i < count; i++) {
		if (i)
			fprintf(f, " ");
		codec_text(f, &sc[i]);
	}
	fprintf(f, "\"");
}

static struct gsm0808_speech_codec make_codec(unsigned flags, uint8_t type, uint16_t cfg)
{
	return (struct gsm0808_speech_codec){
		.fi = flags & 8, .pi = flags & 4, .pt = flags & 2, .tf = flags & 1,
		.type = type, .cfg = cfg,
	};
}

static uint16_t default_cfg(uint8_t type)
{
	switch (type) {
	case GSM0808_SCT_FR3:
	case GSM0808_SCT_HR6:
		return 0x57ff;
	case GSM0808_SCT_HR3:
		return 0x073f;
	case GSM0808_SCT_FR4:
		return 0x15;
	case GSM0808_SCT_FR5:
	case GSM0808_SCT_HR4:
		return 1;
	case GSM0808_SCT_CSD:
		return 0xc0;
	default:
		return 0;
	}
}

static void record_codec_encode(const struct gsm0808_speech_codec *sc)
{
	struct msgb *msg = new_msg(64);
	FILE *f = start(CODEC_ENCODE);

	codec_field(f, sc, 1);
	finish(f, gsm0808_enc_speech_codec2(msg, sc), msg);
}

static void record_codec_decode(const uint8_t *in, size_t len)
{
	struct gsm0808_speech_codec sc;
	FILE *f = start(CODEC_DECODE);
	int rc;
	bool kept;

	memset(&sc, GUARD, sizeof(sc));
	rc = gsm0808_dec_speech_codec(&sc, in, len);
	kept = untouched(&sc, sizeof(sc));
	hex_bytes(f, "input", in, len);
	fprintf(f, ",\"rc\":%d,\"kept\":%d", rc, kept);
	codec_field(f, &sc, kept ? 0 : 1);
	fprintf(f, "}\n");
}

static void record_list_encode(const struct gsm0808_speech_codec_list *scl)
{
	struct msgb *msg = new_msg(1024);
	FILE *f = start(CODEC_LIST_ENCODE);

	codec_field(f, scl->codec, scl->len);
	finish(f, gsm0808_enc_speech_codec_list2(msg, scl), msg);
}

/* C leaves the codecs before a broken one in the array, but not their number. */
static void record_list_decode(const uint8_t *in, size_t len)
{
	static struct gsm0808_speech_codec_list scl;
	FILE *f = start(CODEC_LIST_DECODE);
	int rc;

	memset(&scl, GUARD, sizeof(scl));
	rc = gsm0808_dec_speech_codec_list(&scl, in, len);
	CHECK(rc >= 0 || scl.len == 0);
	hex_bytes(f, "input", in, len);
	fprintf(f, ",\"rc\":%d", rc);
	codec_field(f, scl.codec, scl.len);
	fprintf(f, "}\n");
}

static struct gsm0808_speech_codec_list repeat(uint8_t type, unsigned count)
{
	struct gsm0808_speech_codec_list scl = { .len = count };

	for (unsigned i = 0; i < count; i++)
		scl.codec[i] = make_codec(1 + i % 15, type, default_cfg(type));
	return scl;
}

static void sweep_codecs(void)
{
	static const uint16_t cfgs[] = { 0, 1, 2, 0x80, 0xc0, 0xff, 0x100, 0x1234, 0x57ff, 0xffff };
	static const struct { uint8_t type; uint8_t counts[3]; } long_lists[] = {
		{ GSM0808_SCT_FR1, { 127, 254, 255 } },
		{ GSM0808_SCT_FR5, { 126, 127, 128 } },
		{ GSM0808_SCT_FR3, { 84, 85, 86 } },
		{ GSM0808_SCT_CSD, { 84, 85, 86 } },
	};
	struct gsm0808_speech_codec_list scl;
	struct gsm0808_speech_codec sc;
	uint8_t bytes[256];

	for (unsigned type = 0; type <= 0xff; type++) {
		sc = make_codec(8, type, 0);
		record_codec_encode(&sc);
	}
	for (size_t t = 0; t < ARRAY_SIZE(codec_types); t++) {
		for (unsigned flags = 0; flags < 16; flags++) {
			sc = make_codec(flags, codec_types[t], default_cfg(codec_types[t]));
			record_codec_encode(&sc);
		}
		for (size_t c = 0; c < ARRAY_SIZE(cfgs); c++) {
			sc = make_codec(4, codec_types[t], cfgs[c]);
			record_codec_encode(&sc);
		}
	}

	for (unsigned first = 0; first <= 0xff; first++) {
		const uint8_t in[] = { first, GSM0808_SCT_CSD, 0x12, 0x34, 0x56 };

		for (size_t len = first ? 1 : 0; len <= sizeof(in); len++)
			record_codec_decode(in, len);
	}
	for (unsigned second = 0; second <= 0xff; second++) {
		const uint8_t in[] = { 0x4f, second, 0x12, 0x34, 0x56 };

		record_codec_decode(in, sizeof(in));
	}

	for (unsigned count = 0; count <= 4; count++)
		for (size_t t = 0; t < ARRAY_SIZE(codec_types); t++) {
			scl = repeat(codec_types[t], count);
			record_list_encode(&scl);
		}
	for (size_t i = 0; i < ARRAY_SIZE(long_lists); i++)
		for (size_t c = 0; c < 3; c++) {
			scl = repeat(long_lists[i].type, long_lists[i].counts[c]);
			record_list_encode(&scl);
		}
	scl = repeat(GSM0808_SCT_FR1, 3);
	scl.codec[1].type = 0x0a;
	record_list_encode(&scl);

	/* Every codec, cut off everywhere, and then a codec type that isn't assigned. */
	scl.len = ARRAY_SIZE(codec_types);
	for (size_t t = 0; t < ARRAY_SIZE(codec_types); t++)
		scl.codec[t] = make_codec(t + 1, codec_types[t], default_cfg(codec_types[t]));
	{
		struct msgb *msg = new_msg(1024);

		CHECK(gsm0808_enc_speech_codec_list2(msg, &scl) == msg->len);
		for (size_t len = 0; len <= msg->len - 2u; len++)
			record_list_decode(msg->data + 2, len);
		memcpy(bytes, msg->data + 2, msg->len - 2);
		bytes[msg->len - 2] = 0x4a;
		record_list_decode(bytes, msg->len - 1);
		msgb_free(msg);
	}
	memset(bytes, 0x40, sizeof(bytes));
	record_list_decode(bytes, 255);
}

/* ---- Channel Type ---- */

static void channel_fields(FILE *f, const struct gsm0808_channel_type *ct)
{
	CHECK(ct->perm_spch_len <= ARRAY_SIZE(ct->perm_spch) + 1);
	fprintf(f, ",\"indicator\":%u,\"rate_type\":%u", ct->ch_indctr, ct->ch_rate_type);
	hex_bytes(f, "speech", ct->perm_spch, OSMO_MIN(ct->perm_spch_len, ARRAY_SIZE(ct->perm_spch)));
	fprintf(f, ",\"speech_len\":%u,\"transparent\":%d,\"data_rate\":%u", ct->perm_spch_len,
		ct->data_transparent, ct->data_rate);
	fprintf(f, ",\"allowed_set\":%d,\"allowed\":%u,\"asym_set\":%d,\"asym\":%u",
		ct->data_rate_allowed_is_set, ct->data_rate_allowed, ct->data_asym_pref_is_set,
		ct->data_asym_pref);
}

static void record_channel_encode(const struct gsm0808_channel_type *ct)
{
	struct msgb *msg = new_msg(64);
	FILE *f = start(CHANNEL_ENCODE);

	channel_fields(f, ct);
	finish(f, gsm0808_enc_channel_type(msg, ct), msg);
}

static void record_channel_decode(const uint8_t *in, size_t len)
{
	struct gsm0808_channel_type ct;
	FILE *f = start(CHANNEL_DECODE);
	int rc;
	bool kept;

	memset(&ct, GUARD, sizeof(ct));
	rc = gsm0808_dec_channel_type(&ct, in, len);
	kept = untouched(&ct, sizeof(ct));
	if (kept)
		memset(&ct, 0, sizeof(ct));
	hex_bytes(f, "input", in, len);
	fprintf(f, ",\"rc\":%d,\"kept\":%d", rc, kept);
	channel_fields(f, &ct);
	fprintf(f, "}\n");
}

static void sweep_channels(void)
{
	static const uint8_t speech[] = { 0x21, 0x25, 0x11, 0x01, 0x05, 0x41, 0x42, 0x46, 0x45 };
	static const uint8_t speech_indicators[] = {
		GSM0808_CHAN_SPEECH, GSM0808_CHAN_SPEECH_CTM_TEXT_TELEPHONY
	};
	struct gsm0808_channel_type ct;
	uint8_t in[16];

	for (size_t k = 0; k < ARRAY_SIZE(speech_indicators); k++)
		for (unsigned count = 0; count <= ARRAY_SIZE(speech); count++) {
			ct = (struct gsm0808_channel_type){
				.ch_indctr = speech_indicators[k], .ch_rate_type = GSM0808_SPEECH_PERM,
				.perm_spch_len = count,
			};
			memcpy(ct.perm_spch, speech, count);
			record_channel_encode(&ct);
		}
	for (unsigned rate_type = 0; rate_type <= 0xff; rate_type++) {
		ct = (struct gsm0808_channel_type){
			.ch_indctr = GSM0808_CHAN_SIGN, .ch_rate_type = rate_type,
		};
		record_channel_encode(&ct);
	}
	for (unsigned rate = 0; rate <= 0x3f; rate++) {
		ct = (struct gsm0808_channel_type){
			.ch_indctr = GSM0808_CHAN_DATA, .ch_rate_type = GSM0808_DATA_FULL_BM,
			.data_transparent = true, .data_rate = rate,
		};
		record_channel_encode(&ct);
		ct.data_transparent = false;
		record_channel_encode(&ct);
	}
	for (unsigned allowed = 0; allowed <= 0x7f; allowed++) {
		ct = (struct gsm0808_channel_type){
			.ch_indctr = GSM0808_CHAN_DATA, .ch_rate_type = 0x23, .data_rate = 0x16,
			.data_rate_allowed_is_set = true, .data_rate_allowed = allowed,
		};
		record_channel_encode(&ct);
	}
	for (unsigned asym = 0; asym <= 3; asym++) {
		ct.data_asym_pref_is_set = true;
		ct.data_asym_pref = asym;
		record_channel_encode(&ct);
	}
	/* C has nowhere to put a preference without allowed rates, and drops it. */
	ct.data_rate_allowed_is_set = false;
	record_channel_encode(&ct);

	/* Every octet in each place, then every length. */
	for (unsigned octet = 0; octet <= 0xff; octet++) {
		record_channel_decode((uint8_t[]){ octet, 0x08, 0x21, 0x25 }, 4);
		record_channel_decode((uint8_t[]){ 0x01, octet, 0x21 }, 3);
		record_channel_decode((uint8_t[]){ 0x01, 0x08, octet, 0x25 }, 4);
		record_channel_decode((uint8_t[]){ 0x02, 0x08, octet, 0x0b, 0x20 }, 5);
		record_channel_decode((uint8_t[]){ 0x02, 0x08, 0xd0, octet, 0x20 }, 5);
		record_channel_decode((uint8_t[]){ 0x02, 0x08, 0xd0, 0x8b, octet }, 5);
		record_channel_decode((uint8_t[]){ 0x03, 0x01, octet }, 3);
	}
	for (unsigned indicator = 1; indicator <= 4; indicator++)
		for (unsigned extended = 0; extended <= 12; extended++) {
			in[0] = indicator;
			in[1] = 0x08;
			for (size_t i = 2; i < sizeof(in); i++)
				in[i] = speech[(i - 2) % ARRAY_SIZE(speech)] | (i - 2 < extended ? 0xc0 : 0);
			for (size_t len = 0; len <= sizeof(in); len++)
				record_channel_decode(in, len);
		}

	source = "upstream";
	record_channel_decode((uint8_t[]){ 0x05, 0x0b, 0xa1, 0x25 }, 4);
	record_channel_decode((uint8_t[]){ 0x02, 0x0b, 0x80, 0x00 }, 4);
	record_channel_decode((uint8_t[]){ 0x02, 0x0b, 0xc0 }, 3);
	record_channel_decode((uint8_t[]){ 0x02, 0x0b, 0xc0, 0x80 }, 4);
	record_channel_decode((uint8_t[]){ 0x01, 0x0b, 0xa1, 0xa5 }, 4);
	record_channel_decode((uint8_t[]){ 0x02, 0x0b, 0xd1, 0x8b, 0x20 }, 5);
	source = "sweep";

	for (unsigned indicator = 1; indicator <= 4; indicator++)
		for (unsigned count = 0; count <= ARRAY_SIZE(speech); count++) {
			const char *text;
			FILE *f;

			ct = (struct gsm0808_channel_type){
				.ch_indctr = indicator, .ch_rate_type = 0x1a, .perm_spch_len = count,
			};
			memcpy(ct.perm_spch, speech, count);
			text = gsm0808_channel_type_name(&ct);
			f = start(CHANNEL_NAME);
			channel_fields(f, &ct);
			hex_bytes(f, "text", text, strlen(text));
			fprintf(f, "}\n");
		}
}

/* ---- AMR ---- */

static void record_amr_from_cfg(uint16_t s15_s0)
{
	uint8_t octets[2];
	int rc;
	FILE *f = start(AMR_FROM_CFG);

	memset(octets, GUARD, sizeof(octets));
	CHECK(sizeof(struct gsm48_multi_rate_conf) == sizeof(octets));
	rc = gsm48_mr_cfg_from_gsm0808_sc_cfg((struct gsm48_multi_rate_conf *)octets, s15_s0);
	fprintf(f, ",\"cfg\":%u,\"rc\":%d", s15_s0, rc);
	hex_bytes(f, "octets", octets, sizeof(octets));
	fprintf(f, "}\n");
}

static void sweep_amr(void)
{
	for (unsigned value = 0; value <= 0xff; value++) {
		struct gsm0808_speech_codec sc;
		int type = gsm0808_chan_type_to_speech_codec(value);
		int rc;
		FILE *f;

		memset(&sc, GUARD, sizeof(sc));
		rc = gsm0808_speech_codec_from_chan_type(&sc, value);
		f = start(SPEECH_MAP);
		fprintf(f, ",\"value\":%u,\"type\":%d,\"rc\":%d", value, type, rc);
		codec_field(f, &sc, 1);
		fprintf(f, "}\n");
	}
	for (unsigned full_rate = 0; full_rate <= 1; full_rate++)
		for (unsigned i = 0; i < 16; i++)
			fprintf(start(AMR_MODES), ",\"full_rate\":%u,\"number\":%u,\"modes\":%u}\n",
				full_rate, i, gsm0808_amr_modes_from_cfg[full_rate][i]);
	for (unsigned value = 0; value <= 0xff; value++) {
		const char *text = gsm0808_amr_mode_name(value);
		FILE *f = start(AMR_MODE_NAME);

		fprintf(f, ",\"value\":%u", value);
		hex_bytes(f, "text", text, strlen(text));
		fprintf(f, "}\n");
	}
	for (unsigned modes = 0; modes <= 0xff; modes++)
		for (unsigned full_rate = 0; full_rate <= 1; full_rate++) {
			/* The other octet has no part in it. */
			uint8_t octets[2] = { GUARD, modes };
			const struct gsm48_multi_rate_conf *cfg = (const void *)octets;

			fprintf(start(AMR_TO_CFG), ",\"modes\":%u,\"full_rate\":%u,\"cfg\":%u}\n", modes,
				full_rate, gsm0808_sc_cfg_from_gsm48_mr_cfg(cfg, full_rate));
		}
	/* The low octet decides alone. Record each value of it, and each high octet with none. */
	for (unsigned cfg = 0; cfg <= 0xffff; cfg++) {
		struct gsm48_multi_rate_conf whole, low;

		CHECK(gsm48_mr_cfg_from_gsm0808_sc_cfg(&whole, cfg) ==
		      gsm48_mr_cfg_from_gsm0808_sc_cfg(&low, cfg & 0xff));
		CHECK(memcmp(&whole, &low, sizeof(whole)) == 0);
	}
	for (unsigned low = 0; low <= 0xff; low++)
		record_amr_from_cfg(low);
	for (unsigned high = 1; high <= 0xff; high++)
		record_amr_from_cfg(high << 8);
	source = "upstream";
	record_amr_from_cfg(GSM0808_SC_CFG_DEFAULT_AMR_4_75);
	record_amr_from_cfg(GSM0808_SC_CFG_DEFAULT_AMR_5_90);
	record_amr_from_cfg(GSM0808_SC_CFG_DEFAULT_AMR_6_70);
	record_amr_from_cfg(GSM0808_SC_CFG_DEFAULT_AMR_7_40);
	record_amr_from_cfg(GSM0808_SC_CFG_DEFAULT_AMR_7_95);
	record_amr_from_cfg(GSM0808_SC_CFG_DEFAULT_AMR_10_2);
	record_amr_from_cfg(GSM0808_SC_CFG_DEFAULT_AMR_12_2);
	record_amr_from_cfg(0xffff);
	source = "sweep";
}

/* ---- Encryption and the Call Identifier ---- */

static void record_encrypt_encode(const struct gsm0808_encrypt_info *ei)
{
	struct msgb *msg = new_msg(512);
	FILE *f = start(ENCRYPT_ENCODE);

	hex_bytes(f, "algorithms", ei->perm_algo, ei->perm_algo_len);
	hex_bytes(f, "key", ei->key, ei->key_len);
	finish(f, gsm0808_enc_encrypt_info(msg, ei), msg);
}

static void sweep_encryption(void)
{
	static const uint8_t key_lens[] = { 1, 7, 9, 16, 252 };
	struct gsm0808_encrypt_info ei;
	uint8_t bytes[256];

	for (size_t i = 0; i < sizeof(bytes); i++)
		bytes[i] = i * 7 + 3;
	for (unsigned algorithms = 0; algorithms <= 0xff; algorithms++)
		for (unsigned key_len = 0; key_len <= 8; key_len += 8) {
			memset(&ei, 0, sizeof(ei));
			/* Highest first, which the element can't show. */
			for (unsigned i = 8; i > 0; i--)
				if (algorithms & (1 << (i - 1)))
					ei.perm_algo[ei.perm_algo_len++] = i;
			ei.key_len = key_len;
			memcpy(ei.key, bytes, key_len);
			record_encrypt_encode(&ei);
		}
	for (size_t i = 0; i < ARRAY_SIZE(key_lens); i++) {
		ei = (struct gsm0808_encrypt_info){
			.perm_algo = { 2 }, .perm_algo_len = 1, .key_len = key_lens[i],
		};
		memcpy(ei.key, bytes, ei.key_len);
		record_encrypt_encode(&ei);
	}
	for (unsigned first = 0; first <= 0xff + 12; first++) {
		static const uint8_t lens[] = { 0, 1, 2, 3, 8, 9, 10, 17, 252, 253, 254, 255 };
		size_t len = first <= 0xff ? (first & 1 ? 1 : 9) : lens[first - 0x100];
		FILE *f = start(ENCRYPT_DECODE);
		bool kept;
		int rc;

		bytes[0] = first <= 0xff ? first : 0x0a;
		memset(&ei, GUARD, sizeof(ei));
		rc = gsm0808_dec_encrypt_info(&ei, bytes, len);
		kept = untouched(&ei, sizeof(ei));
		if (kept)
			memset(&ei, 0, sizeof(ei));
		hex_bytes(f, "input", bytes, len);
		fprintf(f, ",\"rc\":%d,\"kept\":%d", rc, kept);
		hex_bytes(f, "algorithms", ei.perm_algo, ei.perm_algo_len);
		fprintf(f, ",\"key_len\":%u", ei.key_len);
		hex_bytes(f, "key", ei.key, 8);
		fprintf(f, "}\n");
	}
	{
		struct msgb *msg = new_msg(64);
		FILE *f = start(KC128_ENCODE);

		hex_bytes(f, "key", bytes, 16);
		finish(f, gsm0808_enc_kc128(msg, bytes), msg);
	}
	for (size_t len = 0; len <= 18; len++) {
		uint8_t key[16];
		FILE *f = start(KC128_DECODE);
		int rc;

		memset(key, GUARD, sizeof(key));
		rc = gsm0808_dec_kc128(key, bytes, len);
		hex_bytes(f, "input", bytes, len);
		fprintf(f, ",\"rc\":%d", rc);
		hex_bytes(f, "key", key, sizeof(key));
		fprintf(f, "}\n");
	}
	for (size_t len = 0; len <= 6; len++) {
		uint32_t call_id = 0x55555555;
		int rc = gsm0808_dec_call_id(&call_id, bytes, len);
		FILE *f = start(CALL_ID_DECODE);

		hex_bytes(f, "input", bytes, len);
		fprintf(f, ",\"rc\":%d,\"call_id\":%u}\n", rc, call_id);
	}
}

/* ---- LCLS ---- */

static void lcls_fields(FILE *f, const struct osmo_lcls *lcls)
{
	fprintf(f, ",\"config\":%u,\"control\":%u,\"needed\":%d,\"gcr\":%d,\"net_len\":%u",
		lcls->config, lcls->control, lcls->corr_needed, lcls->gcr_available, lcls->gcr.net_len);
	hex_bytes(f, "net", lcls->gcr.net, sizeof(lcls->gcr.net));
	fprintf(f, ",\"node\":%u", lcls->gcr.node);
	hex_bytes(f, "cr", lcls->gcr.cr, sizeof(lcls->gcr.cr));
}

static struct osmo_lcls make_lcls(unsigned config, unsigned control, bool needed, unsigned net_len)
{
	return (struct osmo_lcls){
		.config = config, .control = control, .corr_needed = needed,
		.gcr_available = net_len != 0,
		.gcr = {
			.net_len = net_len, .net = { 0xf1, 0xf2, 0xf3, 0xf4, 0xf5 }, .node = 0xdead,
			.cr = { 0x41, 0x42, 0x43, 0x44, 0x45 },
		},
	};
}

static void record_lcls_encode(struct osmo_lcls lcls)
{
	struct msgb *msg = new_msg(64);
	FILE *f = start(LCLS_ENCODE);

	lcls_fields(f, &lcls);
	finish(f, gsm0808_enc_lcls(msg, &lcls), msg);
}

/* An element's value, or "-" without the element. */
static void value_field(FILE *f, const char *key, struct tlv_parsed *tp, uint8_t tag,
			const uint8_t *value, int len)
{
	if (len < 0) {
		fprintf(f, ",\"%s\":\"-\"", key);
		return;
	}
	hex_bytes(f, key, value, len);
	tp->lv[tag].val = value;
	tp->lv[tag].len = len;
}

static void record_lcls_decode(const uint8_t *gcr, int gcr_len, int config, int control, bool not_needed)
{
	struct tlv_parsed tp = {};
	struct osmo_lcls lcls;
	const uint8_t values[] = { config, control };
	FILE *f = start(LCLS_DECODE);
	int rc;

	value_field(f, "in_gcr", &tp, GSM0808_IE_GLOBAL_CALL_REF, gcr, gcr_len);
	value_field(f, "in_config", &tp, GSM0808_IE_LCLS_CONFIG, &values[0], config < 0 ? -1 : 1);
	value_field(f, "in_control", &tp, GSM0808_IE_LCLS_CONN_STATUS_CTRL, &values[1],
		    control < 0 ? -1 : 1);
	value_field(f, "in_not_needed", &tp, GSM0808_IE_LCLS_CORR_NOT_NEEDED, values,
		    not_needed ? 0 : -1);
	memset(&lcls, 0, sizeof(lcls));
	rc = gsm0808_dec_lcls(&lcls, &tp);
	fprintf(f, ",\"rc\":%d", rc);
	lcls_fields(f, &lcls);
	fprintf(f, "}\n");
}

/* The static buffer holds another dump before each call, as it may in a program. */
static void record_dumps(const struct osmo_lcls *lcls)
{
	const struct osmo_lcls other = make_lcls(5, 4, false, 0);
	const char *returned;
	char buf[256];
	FILE *f;

	f = start(LCLS_DUMP);
	lcls_fields(f, lcls);
	osmo_lcls_dump(&other);
	returned = osmo_lcls_dump(lcls);
	hex_bytes(f, "text", returned, strlen(returned));
	osmo_lcls_dump(&other);
	memset(buf, 0, sizeof(buf));
	returned = osmo_lcls_dump_buf(buf, sizeof(buf), lcls);
	hex_bytes(f, "buf", buf, strlen(buf));
	hex_bytes(f, "buf_returned", returned, strlen(returned));
	{
		void *ctx = talloc_new(NULL);

		returned = osmo_lcls_dump_c(ctx, lcls);
		hex_bytes(f, "c_returned", returned, strlen(returned));
		/* What it allocated holds the text, but the caller gets the static buffer. */
		CHECK(returned == osmo_lcls_dump(&other));
		CHECK(talloc_total_blocks(ctx) == 2);
		talloc_free(ctx);
	}
	fprintf(f, "}\n");

	f = start(GCR_DUMP);
	lcls_fields(f, lcls);
	osmo_lcls_dump(&other);
	returned = osmo_gcr_dump(lcls);
	hex_bytes(f, "text", returned, strlen(returned));
	osmo_lcls_dump(&other);
	memset(buf, 0, sizeof(buf));
	returned = osmo_gcr_dump_buf(buf, sizeof(buf), lcls);
	hex_bytes(f, "buf", buf, strlen(buf));
	hex_bytes(f, "buf_returned", returned, strlen(returned));
	fprintf(f, "}\n");
}

static void sweep_lcls(void)
{
	static const uint8_t gcr[] = {
		3, 0xf1, 0xf2, 0xf3, 2, 0xde, 0xad, 5, 0x41, 0x42, 0x43, 0x44, 0x45, 0x99
	};
	static const uint8_t bad_net[] = { 2, 0xf1, 0xf2, 2, 0xde, 0xad, 5, 1, 2, 3, 4, 5, 6 };
	static const uint8_t bad_ref[] = { 3, 0xf1, 0xf2, 0xf3, 2, 0xde, 0xad, 4, 1, 2, 3, 4, 5 };

	for (unsigned net_len = 0; net_len <= 6; net_len++)
		for (unsigned i = 0; i < 8; i++)
			record_lcls_encode(make_lcls(i & 1 ? 2 : 0xff, i & 2 ? 1 : 0xff, i & 4, net_len));
	for (unsigned value = 0; value <= 0xff; value++) {
		record_lcls_encode(make_lcls(value, 0xff, true, 0));
		record_lcls_encode(make_lcls(0xff, value, true, 0));
		record_lcls_decode(gcr, 13, value, -1, false);
		record_lcls_decode(gcr, 13, -1, value, false);
	}
	for (int len = -1; len <= (int)sizeof(gcr); len++)
		record_lcls_decode(gcr, len, 1, 2, true);
	record_lcls_decode(bad_net, sizeof(bad_net), 1, 2, true);
	record_lcls_decode(bad_ref, sizeof(bad_ref), 1, 2, false);
	for (unsigned value = 0; value <= 6; value++)
		for (unsigned net_len = 0; net_len <= 5; net_len += value == 6 ? 1 : 3) {
			struct osmo_lcls lcls = make_lcls(value == 6 ? 0xff : value,
							  value == 6 ? 0xff : value, value & 1, net_len);

			record_dumps(&lcls);
		}
}

/* ---- Upstream's tests ---- */

static void upstream_silent(void)
{
	test_enc_dec_aoip_trasp_addr_v4();
	test_enc_dec_aoip_trasp_addr_v6();
	test_enc_aoip_trasp_addr_msg_too_small();
	test_gsm0808_enc_dec_speech_codec();
	test_gsm0808_enc_dec_speech_codec_ext_with_cfg();
	test_gsm0808_enc_dec_speech_codec_with_cfg();
	test_gsm0808_enc_dec_speech_codec_list();
	test_gsm0808_enc_dec_empty_speech_codec_list();
	test_gsm0808_enc_dec_channel_type_data();
	test_gsm0808_enc_dec_channel_type_data_asym_pref();
	test_gsm0808_enc_dec_channel_type_speech();
	test_gsm0808_enc_dec_channel_type_sign();
	test_gsm0808_dec_channel_type_err();
	test_gsm0808_enc_dec_encrypt_info();
}

static void upstream_amr(void)
{
	test_gsm0808_sc_cfg_from_gsm48_mr_cfg();
	test_gsm48_mr_cfg_from_gsm0808_sc_cfg();
}

/* Runs upstream's tests, which abort on a failure, and fails unless .ok has their output. */
static void check_upstream(void (*tests)(void), const char *ok, bool silent)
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
	if ((size == 0) != silent || !found || (found != ok && found[-1] != '\n' && !silent)) {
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
	for (size_t i = 0; i < SECTION_COUNT; i++) {
		sections[i] = open_memstream(&section_text[i], &section_size[i]);
		CHECK(sections[i]);
	}

	ok = read_file(argv[1]);
	check_upstream(test_enc_dec_lcls, ok, false);
	check_upstream(upstream_silent, ok, true);
	check_upstream(upstream_amr, ok, false);
	free(ok);
	rate_codes();
	sweep_addresses();
	sweep_codecs();
	sweep_channels();
	sweep_amr();
	sweep_encryption();
	sweep_lcls();

	printf("{\"schema\":\"gsm0808_channel-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	for (size_t i = 0; i < SECTION_COUNT; i++) {
		fclose(sections[i]);
		fwrite(section_text[i], 1, section_size[i], stdout);
		free(section_text[i]);
	}
	return EXIT_SUCCESS;
}
