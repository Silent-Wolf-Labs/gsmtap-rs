/*
 * Reference harness for libosmocodec's AMR helpers (gsm690.c).
 *
 * Calls the public API directly and writes NDJSON: a metadata line, then one
 * record per table or call with its return value and complete destinations.
 * Every destination starts filled with FILL and is recorded with GUARD bytes
 * (or GUARD 16-bit words) past the longest frame, so untouched positions show.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <osmocom/codec/codec.h>
#include <osmocom/core/bits.h>
#include <osmocom/core/prbs.h>
#include <osmocom/core/utils.h>

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define GUARD 4
#define FILL 0xa5
#define FILL16 0xa5a5
/* The longest AMR frame, 12.2 kbit/s, has 244 bits. */
#define MAX_BITS 244
#define BITS_LEN (MAX_BITS + GUARD)
/* 12.2 kbit/s has the most parameters. */
#define MAX_PARAMS 57
#define PARAMS_LEN (MAX_PARAMS + GUARD)
/* Two header bytes and the longest octet-aligned frame, 31 bytes, then the guard. */
#define PAYLOAD_LEN (2 + 31 + GUARD)
/* The payload length upstream's test_amr_rt passes. */
#define UPSTREAM_PAYLOAD_LEN 34

static const unsigned int mode_bits[8] = { 95, 103, 118, 134, 148, 159, 204, 244 };

static const uint16_t *const dhf[8] = {
	osmo_amr_dhf_4_75, osmo_amr_dhf_5_15, osmo_amr_dhf_5_90, osmo_amr_dhf_6_70,
	osmo_amr_dhf_7_40, osmo_amr_dhf_7_95, osmo_amr_dhf_10_2, osmo_amr_dhf_12_2,
};

static void hex(const uint8_t *bytes, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++)
		printf("%02x", bytes[i]);
}

static void words(const uint16_t *values, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++)
		printf(i ? " %u" : "%u", values[i]);
}

static void table16(const char *name, const uint16_t *values, size_t len)
{
	printf("{\"kind\":\"table\",\"name\":\"%s\",\"values\":\"", name);
	words(values, len);
	printf("\"}\n");
}

static void table8(const char *name, const uint8_t *values, size_t len)
{
	size_t i;

	printf("{\"kind\":\"table\",\"name\":\"%s\",\"values\":\"", name);
	for (i = 0; i < len; i++)
		printf(i ? " %u" : "%u", values[i]);
	printf("\"}\n");
}

static void tables(void)
{
	table16("gsm690_4_75_bitorder", gsm690_4_75_bitorder, 95);
	table16("gsm690_5_15_bitorder", gsm690_5_15_bitorder, 103);
	table16("gsm690_5_9_bitorder", gsm690_5_9_bitorder, 118);
	table16("gsm690_6_7_bitorder", gsm690_6_7_bitorder, 134);
	table16("gsm690_7_4_bitorder", gsm690_7_4_bitorder, 148);
	table16("gsm690_7_95_bitorder", gsm690_7_95_bitorder, 159);
	table16("gsm690_10_2_bitorder", gsm690_10_2_bitorder, 204);
	table16("gsm690_12_2_bitorder", gsm690_12_2_bitorder, 244);
	table8("gsm690_bitlength", gsm690_bitlength, AMR_NO_DATA + 1);
	table8("osmo_amr_sbits_per_mode", osmo_amr_sbits_per_mode, AMR_NO_DATA + 1);
	table8("osmo_amr_params_per_mode", osmo_amr_params_per_mode, AMR_NO_DATA + 1);
	table16("osmo_amr_dhf_4_75", osmo_amr_dhf_4_75, 17);
	table16("osmo_amr_dhf_5_15", osmo_amr_dhf_5_15, 19);
	table16("osmo_amr_dhf_5_90", osmo_amr_dhf_5_90, 19);
	table16("osmo_amr_dhf_6_70", osmo_amr_dhf_6_70, 19);
	table16("osmo_amr_dhf_7_40", osmo_amr_dhf_7_40, 19);
	table16("osmo_amr_dhf_7_95", osmo_amr_dhf_7_95, 23);
	table16("osmo_amr_dhf_10_2", osmo_amr_dhf_10_2, 39);
	table16("osmo_amr_dhf_12_2", osmo_amr_dhf_12_2, 57);
}

static void types(void)
{
	static const int values[] = { -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 255 };
	size_t i;

	for (i = 0; i < ARRAY_SIZE(values); i++) {
		enum osmo_amr_type type = values[i];
		printf("{\"kind\":\"type\",\"value\":%d,\"name\":\"%s\",\"is_speech\":%d}\n",
		       values[i], osmo_amr_type_name(type), osmo_amr_is_speech(type));
	}
}

/* Unpacked bits from the C library's PRBS15, restarted for each input. */
static void prbs_bits(ubit_t *bits, size_t len)
{
	struct osmo_prbs_state state;

	osmo_prbs_state_init(&state, &osmo_prbs15);
	osmo_prbs_get_ubits(bits, len, &state);
}

static void prbs_words(uint16_t *values, size_t len)
{
	ubit_t bits[16 * MAX_PARAMS];
	size_t i;

	prbs_bits(bits, sizeof(bits));
	for (i = 0; i < len; i++) {
		unsigned int b;
		values[i] = 0;
		for (b = 0; b < 16; b++)
			values[i] = (values[i] << 1) | bits[16 * i + b];
	}
}

/* The s-bits of a mode's decoder homing frame, from C's own conversion. */
static void dhf_sbits(ubit_t *bits, int mode)
{
	memset(bits, 0, MAX_BITS);
	osmo_amr_param_to_sbits(bits, dhf[mode], mode);
}

static void input_bits(ubit_t *bits, const char *pattern, int mode)
{
	size_t i;

	if (!strcmp(pattern, "ones")) {
		memset(bits, 1, MAX_BITS);
	} else if (!strcmp(pattern, "alternate")) {
		for (i = 0; i < MAX_BITS; i++)
			bits[i] = i & 1;
	} else if (!strcmp(pattern, "dhf")) {
		dhf_sbits(bits, mode);
	} else {
		prbs_bits(bits, MAX_BITS);
	}
}

static void reorder(bool to_d, const char *name, const char *pattern, int mode, unsigned int n_bits)
{
	ubit_t in[MAX_BITS];
	ubit_t out[BITS_LEN];
	int rc;

	input_bits(in, pattern, mode);
	memset(out, FILL, sizeof(out));
	if (to_d)
		rc = osmo_amr_s_to_d(out, in, n_bits, mode);
	else
		rc = osmo_amr_d_to_s(out, in, n_bits, mode);
	printf("{\"kind\":\"%s\",\"case\":\"%s\",\"mode\":%d,\"n_bits\":%u,\"in\":\"",
	       to_d ? "s_to_d" : "d_to_s", name, mode, n_bits);
	hex(in, sizeof(in));
	printf("\",\"rc\":%d,\"out\":\"", rc);
	hex(out, sizeof(out));
	printf("\"}\n");
}

static void reorders(bool to_d)
{
	static const int bad_modes[] = { 8, 9, 15, 16, -1 };
	int mode;
	size_t i;

	for (mode = AMR_4_75; mode <= AMR_12_2; mode++) {
		unsigned int len = mode_bits[mode];

		reorder(to_d, "prbs", "prbs", mode, len);
		reorder(to_d, "ones", "ones", mode, len);
		reorder(to_d, "alternate", "alternate", mode, len);
		if (to_d)
			reorder(to_d, "dhf", "dhf", mode, len);
		reorder(to_d, "n_bits_zero", "prbs", mode, 0);
		reorder(to_d, "n_bits_one", "prbs", mode, 1);
		reorder(to_d, "n_bits_half", "prbs", mode, len / 2);
		reorder(to_d, "n_bits_short", "prbs", mode, len - 1);
		reorder(to_d, "n_bits_long", "prbs", mode, len + 1);
	}
	reorder(to_d, "n_bits_max", "prbs", AMR_12_2, 65535);
	for (i = 0; i < ARRAY_SIZE(bad_modes); i++)
		reorder(to_d, "bad_mode", "prbs", bad_modes[i], 0);
	reorder(to_d, "bad_mode_sid_bits", "prbs", AMR_SID, 39);
}

static void param_to_sbits(const char *name, int mode)
{
	uint16_t param[MAX_PARAMS];
	ubit_t out[BITS_LEN];
	size_t i;
	int rc;

	if (!strcmp(name, "dhf")) {
		memset(param, 0, sizeof(param));
		memcpy(param, dhf[mode], osmo_amr_params_per_mode[mode] * sizeof(uint16_t));
	} else if (!strcmp(name, "max")) {
		for (i = 0; i < MAX_PARAMS; i++)
			param[i] = 0xffff;
	} else {
		prbs_words(param, MAX_PARAMS);
	}
	memset(out, FILL, sizeof(out));
	rc = osmo_amr_param_to_sbits(out, param, mode);
	printf("{\"kind\":\"param_to_sbits\",\"case\":\"%s\",\"mode\":%d,\"param\":\"", name, mode);
	words(param, MAX_PARAMS);
	printf("\",\"rc\":%d,\"s_bits\":\"", rc);
	hex(out, sizeof(out));
	printf("\"}\n");
}

static void sbits_to_param(const char *name, int mode)
{
	ubit_t in[MAX_BITS];
	uint16_t param[PARAMS_LEN];
	size_t i;
	int rc;

	input_bits(in, name, mode);
	for (i = 0; i < PARAMS_LEN; i++)
		param[i] = FILL16;
	rc = osmo_amr_sbits_to_param(param, in, mode);
	printf("{\"kind\":\"sbits_to_param\",\"case\":\"%s\",\"mode\":%d,\"s_bits\":\"", name, mode);
	hex(in, sizeof(in));
	printf("\",\"rc\":%d,\"param\":\"", rc);
	words(param, PARAMS_LEN);
	printf("\"}\n");
}

static void params(void)
{
	static const int bad_modes[] = { 9, 15, 16, -1 };
	int mode;
	size_t i;

	for (mode = AMR_4_75; mode <= AMR_SID; mode++) {
		if (mode != AMR_SID)
			param_to_sbits("dhf", mode);
		param_to_sbits("max", mode);
		param_to_sbits("prbs", mode);
	}
	for (i = 0; i < ARRAY_SIZE(bad_modes); i++)
		param_to_sbits("bad_mode", bad_modes[i]);
	for (mode = AMR_4_75; mode <= AMR_SID; mode++) {
		if (mode != AMR_SID)
			sbits_to_param("dhf", mode);
		sbits_to_param("ones", mode);
		sbits_to_param("prbs", mode);
	}
	for (i = 0; i < ARRAY_SIZE(bad_modes); i++)
		sbits_to_param("bad_mode", bad_modes[i]);
}

static void rtp_enc(const char *name, int cmr, int ft, int bfi)
{
	uint8_t payload[PAYLOAD_LEN];
	int rc;

	memset(payload, FILL, sizeof(payload));
	rc = osmo_amr_rtp_enc(payload, cmr, (enum osmo_amr_type)ft, (enum osmo_amr_quality)bfi);
	printf("{\"kind\":\"rtp_enc\",\"case\":\"%s\",\"cmr\":%d,\"ft\":%d,\"bfi\":%d,\"rc\":%d,\"payload\":\"",
	       name, cmr, ft, bfi, rc);
	hex(payload, sizeof(payload));
	printf("\"}\n");
}

static void rtp_encs(void)
{
	int value;

	for (value = 0; value <= 16; value++)
		rtp_enc("cmr", value, AMR_12_2, AMR_GOOD);
	rtp_enc("cmr", 255, AMR_12_2, AMR_GOOD);
	for (value = -1; value <= 16; value++)
		rtp_enc("ft_good", 15, value, AMR_GOOD);
	for (value = -1; value <= 16; value++)
		rtp_enc("ft_bad", 15, value, AMR_BAD);
	for (value = 0; value <= 3; value++)
		rtp_enc("bfi", 2, AMR_SID, value);
}

/* Initial values of the decoder's outputs, so outputs C leaves alone show. */
#define CMR_INIT 0xee
#define CMI_INIT -100
#define FT_INIT -2
#define BFI_INIT -3
#define STI_INIT -101

static void rtp_dec(const char *name, const uint8_t *payload, int payload_len, bool outputs)
{
	uint8_t cmr = CMR_INIT;
	int8_t cmi = CMI_INIT, sti = STI_INIT;
	enum osmo_amr_type ft = FT_INIT;
	enum osmo_amr_quality bfi = BFI_INIT;
	int rc;

	if (outputs)
		rc = osmo_amr_rtp_dec(payload, payload_len, &cmr, &cmi, &ft, &bfi, &sti);
	else
		rc = osmo_amr_rtp_dec(payload, payload_len, NULL, NULL, NULL, NULL, NULL);
	printf("{\"kind\":\"rtp_dec\",\"case\":\"%s\",\"outputs\":%d,\"payload_len\":%d,\"payload\":\"",
	       name, outputs, payload_len);
	if (payload)
		hex(payload, PAYLOAD_LEN);
	printf("\",\"rc\":%d,\"cmr\":%u,\"cmi\":%d,\"ft\":%d,\"bfi\":%d,\"sti\":%d}\n",
	       rc, cmr, cmi, (int)ft, (int)bfi, sti);
}

/* A payload with the given header, the rest filled from the PRBS. */
static void header(uint8_t *payload, uint8_t cmr_byte, uint8_t toc)
{
	ubit_t bits[8 * PAYLOAD_LEN];

	prbs_bits(bits, sizeof(bits));
	osmo_ubit2pbit(payload, bits, sizeof(bits));
	payload[0] = cmr_byte;
	payload[1] = toc;
}

/* A SID frame: d(0) to d(34) from the PRBS, d(35) the STI and d(36) to d(38) the mode
 * indication, built from its least significant bit as TS 26.101 4.2.3 specifies. */
static void sid(uint8_t *payload, int sti, int mi, int padding)
{
	ubit_t d[40];
	int i;

	header(payload, 0x20, (AMR_SID << 3) | 0x04);
	prbs_bits(d, 35);
	d[35] = sti;
	for (i = 0; i < 3; i++)
		d[36 + i] = (mi >> i) & 1;
	d[39] = padding;
	osmo_ubit2pbit(payload + 2, d, 40);
}

static void rtp_decs(void)
{
	/* The core frame bytes of each frame type in octet-aligned mode (RFC 4867 4.4.3). */
	static const int frame_bytes[16] = { 12, 13, 15, 17, 19, 20, 26, 31, 5, 0, 0, 0, 0, 0, 0, 0 };
	static const uint8_t sid_update[] = { 0x20, 0x44, 0x29, 0xc2, 0x92, 0x91, 0xf4 };
	static const uint8_t sid_first[] = { 0x20, 0x44, 0x00, 0x00, 0x00, 0x00, 0x04 };
	uint8_t payload[PAYLOAD_LEN];
	int ft, sti, mi, len, value;

	for (ft = 0; ft <= 15; ft++) {
		int need = 2 + frame_bytes[ft];
		int lens[] = { 0, 1, 2, need - 2, need - 1, need, need + 1 };
		int last = -1;
		size_t i;

		header(payload, 0x70, (ft << 3) | 0x04);
		for (i = 0; i < ARRAY_SIZE(lens); i++) {
			len = lens[i];
			if (len <= last)
				continue;
			last = len;
			rtp_dec("length", payload, len, true);
		}
	}
	for (sti = 0; sti <= 1; sti++) {
		for (mi = 0; mi <= 7; mi++) {
			sid(payload, sti, mi, 0);
			rtp_dec("sid", payload, 7, true);
		}
	}
	sid(payload, 1, 5, 1);
	rtp_dec("sid_padding", payload, 7, true);
	sid(payload, 1, 6, 0);
	rtp_dec("sid_short", payload, 5, true);
	rtp_dec("sid_short", payload, 6, true);

	header(payload, 0x70, 0x80 | (AMR_12_2 << 3) | 0x04);
	rtp_dec("compound", payload, 33, true);
	header(payload, 0x70, AMR_12_2 << 3);
	rtp_dec("quality_bad", payload, 33, true);
	/* Q set and both padding bits of the ToC entry set. */
	header(payload, 0x70, (AMR_12_2 << 3) | 0x07);
	rtp_dec("toc_reserved_bits", payload, 33, true);
	for (value = 0; value <= 15; value++) {
		header(payload, (value << 4) | 0x0f, (AMR_NO_DATA << 3) | 0x04);
		rtp_dec("cmr", payload, 2, true);
	}
	rtp_dec("null_payload", NULL, 7, true);
	header(payload, 0x70, (AMR_12_2 << 3) | 0x04);
	rtp_dec("negative_length", payload, -1, true);
	rtp_dec("null_outputs", payload, 33, false);
	sid(payload, 1, 3, 0);
	rtp_dec("null_outputs", payload, 7, false);

	/* upstream's test_sid_dec, from safe backing storage */
	memset(payload, FILL, sizeof(payload));
	memcpy(payload, sid_first, sizeof(sid_first));
	rtp_dec("upstream_sid_first", payload, 7, true);
	memset(payload, FILL, sizeof(payload));
	memcpy(payload, sid_update, sizeof(sid_update));
	rtp_dec("upstream_sid_update", payload, 7, true);
	rtp_dec("upstream_null", NULL, 7, true);
}

/* upstream's test_amr_rt: encode a header, then decode it. */
static void round_trips(void)
{
	static const int cases[][3] = {
		{ 0, AMR_NO_DATA, AMR_BAD },
		{ 0, AMR_NO_DATA, AMR_GOOD },
		{ AMR_12_2, AMR_12_2, AMR_BAD },
		{ AMR_12_2, AMR_12_2, AMR_GOOD },
		{ AMR_7_40, AMR_7_40, AMR_BAD },
		{ AMR_7_40, AMR_7_40, AMR_GOOD },
	};
	uint8_t payload[PAYLOAD_LEN];
	size_t i;

	for (i = 0; i < ARRAY_SIZE(cases); i++) {
		rtp_enc("upstream_round_trip", cases[i][0], cases[i][1], cases[i][2]);
		memset(payload, FILL, sizeof(payload));
		osmo_amr_rtp_enc(payload, cases[i][0], cases[i][1], cases[i][2]);
		rtp_dec("upstream_round_trip", payload, UPSTREAM_PAYLOAD_LEN, true);
	}
}

int main(void)
{
	printf("{\"schema\":\"codec-amr-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	tables();
	types();
	reorders(true);
	reorders(false);
	params();
	rtp_encs();
	rtp_decs();
	round_trips();
	return 0;
}
