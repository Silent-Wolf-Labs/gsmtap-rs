/*
 * Reference harness for libosmocoding's GSM 05.03 TCH/AFS (AMR full rate) coding and
 * TCH/AFS DTX frame detection.
 *
 * Calls the public API directly and writes NDJSON: a metadata line, then one record per
 * table or call. The arguments are upstream's tests/dtx/dtx_gsm0503_test.c and
 * dtx_gsm0503_test.ok; the TCH/AFS cases of that test are replayed and the run fails if
 * a result differs from the .ok file.
 *
 * libosmocoding has no encoder for the DTX frames (SID_FIRST, SID_UPDATE and ONSET). The
 * harness builds those inputs from the layouts in 3GPP TS 45.003 clause 3.9, using the
 * library's own CRC, convolutional code, interleavers and burst mapping. They are inputs
 * only: every recorded result comes from a call into the library.
 *
 * Building with -DTCH_AFS_BACKEND=gen, sse or sse_avx replaces the library's decoder
 * with the unchanged pinned source, forced to that backend. The runner uses this only to
 * compare backends. Fixtures come from the linked library.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <osmocom/coding/gsm0503_amr_dtx.h>
#include <osmocom/coding/gsm0503_coding.h>
#include <osmocom/coding/gsm0503_interleaving.h>
#include <osmocom/coding/gsm0503_mapping.h>
#include <osmocom/coding/gsm0503_parity.h>
#include <osmocom/coding/gsm0503_tables.h>
#include <osmocom/core/bits.h>
#include <osmocom/core/conv.h>
#include <osmocom/core/crc16gen.h>
#include <osmocom/core/utils.h>
#include <osmocom/gsm/gsm0503.h>
#include <osmocom/gsm/protocol/gsm_04_08.h>

#ifdef TCH_AFS_BACKEND
#include "conv_acc.c"
#define FORCE_(simd) INIT_POINTERS(simd)
#define FORCE(simd) FORCE_(simd)
#endif

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define BURST_BITS 116
#define BURST_DATA_BITS 114
#define BURSTS 8
#define BURSTS_LEN (BURSTS * BURST_BITS)
#define STREAM_BURSTS 12
#define CODED_LEN 456
#define MAX_FRAME 31
#define GUARD 4
#define FILL 0xa5
#define SEEDS 2
#define NO_DTX -1
/* Written before a decode into the outputs the call may leave alone. */
#define SENTINEL 0xee
#define MODE_ID_SENTINEL 99
/* The FACCH/F decision reads hu(B) of the first four bursts and hl(B) of the last four. */
#define FLAG(burst) ((burst) * BURST_BITS + ((burst) < 4 ? 58 : 57))

/* Indexed by AMR mode: 0 is 4.75 kbit/s, 7 is 12.2 kbit/s. */
static const int mode_bits[8] = { 95, 103, 118, 134, 148, 159, 204, 244 };
static const int mode_bytes[8] = { 12, 13, 15, 17, 19, 20, 26, 31 };

/* Active codec sets used throughout: together they reach every mode at every index. */
static const uint8_t acs_low[4] = { 0, 1, 2, 3 };
static const uint8_t acs_high[4] = { 4, 5, 6, 7 };
static const uint8_t acs_mixed[4] = { 7, 5, 2, 0 };

/*
 * TS 45.003 clause 3.9 table: in-band data for SID, RATSCCH and ONSET frames, ic(0) first.
 * The table lists ic(15) first; these are its rows reversed.
 */
static const ubit_t ic16[4][16] = {
	{ 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 1, 0 },
	{ 0, 0, 0, 1, 1, 1, 0, 1, 0, 1, 1, 1, 1, 1, 0, 0 },
	{ 1, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1 },
	{ 0, 0, 1, 0, 1, 0, 1, 1, 1, 0, 1, 0, 0, 1, 1, 1 },
};
/* TS 45.003 clauses 3.9.1.3 and 3.9.2.2: the identification marker's 9-bit sequence. */
static const ubit_t marker[9] = { 0, 1, 0, 0, 1, 1, 1, 1, 0 };

static uint32_t seed;

static uint32_t next_random(void)
{
	seed = 1664525u * seed + 1013904223u;
	return seed >> 8;
}

static void hex(const char *field, const void *data, size_t len)
{
	const uint8_t *bytes = data;
	size_t i;

	printf(",\"%s\":\"", field);
	for (i = 0; i < len; i++)
		printf("%02x", bytes[i]);
	printf("\"");
}

static void tables(void)
{
	unsigned int i, j;

	printf("{\"kind\":\"table\",\"name\":\"gsm0503_afs_ic_ubit\",\"values\":\"");
	for (i = 0; i < 4; i++)
		for (j = 0; j < 8; j++)
			printf("%s%u", i || j ? " " : "", gsm0503_afs_ic_ubit[i][j]);
	printf("\"}\n");
	printf("{\"kind\":\"table\",\"name\":\"gsm0503_afs_ic_sbit\",\"values\":\"");
	for (i = 0; i < 4; i++)
		for (j = 0; j < 8; j++)
			printf("%s%d", i || j ? " " : "", gsm0503_afs_ic_sbit[i][j]);
	printf("\"}\n");
	for (i = AMR_OTHER; i <= AHS_SID_UPDATE_INH; i++)
		printf("{\"kind\":\"dtx_name\",\"value\":%u,\"name\":\"%s\"}\n", i, gsm0503_amr_dtx_frame_name(i));
}

/* Encodes into bursts that start as FILL and records the call. */
static int encode_record(const char *name, const uint8_t *data, int len, int codec_mode_req, const uint8_t *codec,
			 int codecs, uint8_t ft, uint8_t cmr, ubit_t *bursts)
{
	ubit_t recorded[BURSTS_LEN + GUARD];
	int rc;

	memset(recorded, FILL, sizeof(recorded));
	rc = gsm0503_tch_afs_encode(recorded, data, len, codec_mode_req, codec, codecs, ft, cmr);
	printf("{\"kind\":\"encode\",\"case\":\"%s\",\"len\":%d", name, len);
	hex("data", data, len < 0 ? 0 : len);
	printf(",\"codec_mode_req\":%d", codec_mode_req);
	hex("codec", codec, codecs < 0 ? 0 : codecs);
	printf(",\"ft\":%u,\"cmr\":%u,\"rc\":%d", ft, cmr, rc);
	hex("bursts", recorded, sizeof(recorded));
	printf("}\n");
	if (bursts)
		memcpy(bursts, recorded, BURSTS_LEN);
	return rc;
}

/* Decodes with gsm0503_tch_afs_decode(), or gsm0503_tch_afs_decode_dtx() when dtx_in isn't NO_DTX. */
static int decode_record(const char *name, const sbit_t *soft, int codec_mode_req, const uint8_t *codec, int codecs,
			 uint8_t ft_in, int dtx_in, uint8_t *dtx_out)
{
	uint8_t data[MAX_FRAME + GUARD], codec_copy[8];
	uint8_t ft = ft_in, cmr = SENTINEL, dtx = dtx_in;
	int n_errors = -1, n_bits_total = -1, rc;

	memset(data, FILL, sizeof(data));
	memcpy(codec_copy, codec, codecs);
	if (dtx_in == NO_DTX)
		rc = gsm0503_tch_afs_decode(data, soft, codec_mode_req, codec_copy, codecs, &ft, &cmr, &n_errors,
					    &n_bits_total);
	else
		rc = gsm0503_tch_afs_decode_dtx(data, soft, codec_mode_req, codec_copy, codecs, &ft, &cmr,
						&n_errors, &n_bits_total, &dtx);
	printf("{\"kind\":\"decode\",\"case\":\"%s\",\"codec_mode_req\":%d", name, codec_mode_req);
	hex("codec", codec, codecs);
	printf(",\"ft_in\":%u,\"cmr_in\":%u,\"dtx_in\":%d", ft_in, SENTINEL, dtx_in);
	hex("input", soft, BURSTS_LEN);
	printf(",\"rc\":%d,\"ft\":%u,\"cmr\":%u", rc, ft, cmr);
	if (dtx_in == NO_DTX)
		printf(",\"dtx\":null");
	else
		printf(",\"dtx\":%u", dtx);
	printf(",\"n_errors\":%d,\"n_bits_total\":%d", n_errors, n_bits_total);
	hex("data", data, sizeof(data));
	printf("}\n");
	if (dtx_out)
		*dtx_out = dtx;
	return rc;
}

/*
 * in_band is the in-band data the harness put where the frame type it built carries one,
 * or -1 when it built none: an input, not a result.
 */
static void detect_record(const char *name, const sbit_t *coded, int in_band)
{
	int n_errors = -1, n_bits_total = -1, mode_id = MODE_ID_SENTINEL;
	enum gsm0503_amr_dtx_frames frame;

	frame = gsm0503_detect_afs_dtx_frame2(&n_errors, &n_bits_total, &mode_id, coded);
	printf("{\"kind\":\"detect\",\"case\":\"%s\",\"in_band\":%d", name, in_band);
	hex("input", coded, CODED_LEN);
	printf(",\"frame\":%u,\"n_errors\":%d,\"n_bits_total\":%d,\"mode_id\":%d}\n", frame, n_errors,
	       n_bits_total, mode_id);
}

/*
 * Turns bursts into soft bits. Positions left as FILL belong to the neighbouring blocks:
 * data bits get random soft bits, and stealing flags read as speech, so that only the
 * dedicated cases change the FACCH decision.
 */
static void soften(sbit_t *soft, const ubit_t *bursts, size_t len, int level)
{
	size_t i;

	for (i = 0; i < len; i++) {
		unsigned int bit = i % BURST_BITS;

		if (bursts[i] != FILL)
			soft[i] = bursts[i] ? -level : level;
		else if (bit == 57 || bit == 58)
			soft[i] = level;
		else
			soft[i] = (int)(next_random() % 255) - 127;
	}
}

static void random_bytes(uint8_t *data, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++)
		data[i] = next_random() & 0xff;
}

static const uint8_t *acs_for(unsigned int mode)
{
	return mode < 4 ? acs_low : acs_high;
}

static void encode_cases(void)
{
	static const uint8_t bad_codec[4] = { 8, 1, 2, 3 };
	uint8_t data[64];
	char name[80];
	unsigned int mode, bit, id, i;

	/* Every bit of every mode. The in-band data, sent as a CMR, cycles with the bit. */
	for (mode = 0; mode < 8; mode++)
		for (bit = 0; bit < (unsigned int)mode_bits[mode]; bit++) {
			memset(data, 0, sizeof(data));
			data[bit / 8] = 0x80 >> (bit % 8);
			snprintf(name, sizeof(name), "walking_bit_%u", mode);
			encode_record(name, data, mode_bytes[mode], 1, acs_for(mode), 4, mode % 4, bit % 4, NULL);
		}
	for (mode = 0; mode < 8; mode++) {
		snprintf(name, sizeof(name), "random_%u", mode);
		for (id = 0; id < 4; id++) {
			random_bytes(data, sizeof(data));
			encode_record(name, data, mode_bytes[mode], 1, acs_for(mode), 4, mode % 4, id, NULL);
		}
		/* As a CMI: the in-band data is the frame type. */
		random_bytes(data, sizeof(data));
		encode_record(name, data, mode_bytes[mode], 0, acs_for(mode), 4, mode % 4, SENTINEL, NULL);
		snprintf(name, sizeof(name), "bfi_%u", mode);
		encode_record(name, data, 0, 0, acs_for(mode), 4, mode % 4, 0, NULL);
		encode_record(name, data, 0, 1, acs_for(mode), 4, mode % 4, 3 - mode % 4, NULL);
		snprintf(name, sizeof(name), "invalid_length_%u", mode);
		encode_record(name, data, mode_bytes[mode] - 1, 0, acs_for(mode), 4, mode % 4, 0, NULL);
		encode_record(name, data, mode_bytes[mode] + 1, 0, acs_for(mode), 4, mode % 4, 0, NULL);
	}
	for (i = 0; i < 4; i++) {
		random_bytes(data, sizeof(data));
		encode_record("mixed_acs", data, mode_bytes[acs_mixed[i]], 0, acs_mixed, 4, i, 0, NULL);
		random_bytes(data, sizeof(data));
		encode_record("random_facch", data, GSM_MACBLOCK_LEN, 0, acs_low, 4, i, 0, NULL);
	}
	/* FACCH is encoded before the frame type and in-band data are checked. */
	encode_record("facch_invalid_ft", data, GSM_MACBLOCK_LEN, 0, acs_low, 4, 9, 9, NULL);
	encode_record("invalid_length", data, -1, 0, acs_low, 4, 0, 0, NULL);
	encode_record("invalid_length", data, 33, 0, acs_low, 4, 0, 0, NULL);
	/* The frame type must index the codec set. */
	encode_record("ft_outside_acs", data, mode_bytes[2], 0, acs_low, 2, 2, 0, NULL);
	encode_record("ft_outside_acs", data, mode_bytes[0], 0, acs_low, 0, 0, 0, NULL);
	/* The in-band data has four values. */
	encode_record("cmr_out_of_range", data, mode_bytes[0], 1, acs_low, 4, 0, 4, NULL);
	encode_record("cmr_out_of_range", data, mode_bytes[0], 1, acs_low, 4, 0, 255, NULL);
	memcpy(data + 32, acs_low, 4);
	memcpy(data + 36, acs_high, 4);
	encode_record("ft_out_of_range", data, mode_bytes[4], 0, data + 32, 8, 4, 0, NULL);
	/* A codec number that isn't an AMR mode. */
	encode_record("unknown_codec", data, mode_bytes[0], 0, bad_codec, 4, 0, 0, NULL);
}

/* Decodes one speech block in many conditions. */
static void decode_speech(const char *kind, const uint8_t *data, int len, const uint8_t *codec, uint8_t ft)
{
	static const int levels[] = { 127, 64, 8, 1 };
	static const unsigned int erased[][BURSTS] = {
		{ 1, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, 0, 0, 0, 0, 0, 1 }, { 1, 1, 0, 0, 0, 0, 0, 0 },
		{ 1, 0, 1, 0, 1, 0, 1, 0 }, { 0, 0, 0, 0, 1, 1, 1, 1 },
	};
	static const unsigned int flips[] = { 1, 8, 32, 64, 128 };
	static const int noise[] = { 32, 96, 192 };
	static const int flag_values[] = { -127, -1, 0, 1, 127 };
	ubit_t bursts[BURSTS_LEN];
	sbit_t soft[BURSTS_LEN], clean[BURSTS_LEN];
	char name[80];
	size_t i, j;
	unsigned int run, count, position;

	snprintf(name, sizeof(name), "%s_source", kind);
	if (encode_record(name, data, len, 0, codec, 4, ft, 0, bursts) != 0) {
		fprintf(stderr, "encoding failed\n");
		exit(EXIT_FAILURE);
	}
	soften(clean, bursts, BURSTS_LEN, 127);

	for (i = 0; i < ARRAY_SIZE(levels); i++) {
		soften(soft, bursts, BURSTS_LEN, levels[i]);
		snprintf(name, sizeof(name), "%s_clean_%d", kind, levels[i]);
		decode_record(name, soft, 0, codec, 4, SENTINEL, NO_DTX, NULL);
	}
	/* The block's in-band data read as a CMR: the frame type comes from ft. */
	snprintf(name, sizeof(name), "%s_cmr_phase", kind);
	decode_record(name, clean, 1, codec, 4, ft, NO_DTX, NULL);
	decode_record(name, clean, 1, codec, 4, (ft + 1) % 4, NO_DTX, NULL);
	snprintf(name, sizeof(name), "%s_dtx", kind);
	decode_record(name, clean, 0, codec, 4, SENTINEL, AMR_OTHER, NULL);
	decode_record(name, clean, 1, codec, 4, ft, AFS_ONSET, NULL);
	for (i = 0; i < ARRAY_SIZE(erased); i++) {
		memcpy(soft, clean, sizeof(soft));
		for (j = 0; j < BURSTS; j++)
			if (erased[i][j])
				memset(soft + j * BURST_BITS, 0, BURST_BITS);
		snprintf(name, sizeof(name), "%s_erased_bursts_%zu", kind, i);
		decode_record(name, soft, 0, codec, 4, SENTINEL, NO_DTX, NULL);
	}
	for (i = 0; i < ARRAY_SIZE(flips); i++)
		for (run = 0; run < SEEDS; run++) {
			uint8_t flipped[BURSTS_LEN] = { 0 };

			memcpy(soft, clean, sizeof(soft));
			for (count = 0; count < flips[i];) {
				position = next_random() % BURSTS_LEN;
				if (flipped[position])
					continue;
				flipped[position] = 1;
				soft[position] = -soft[position];
				count++;
			}
			snprintf(name, sizeof(name), "%s_flips_%u", kind, flips[i]);
			decode_record(name, soft, 0, codec, 4, SENTINEL, NO_DTX, NULL);
		}
	for (i = 0; i < ARRAY_SIZE(noise); i++)
		for (run = 0; run < SEEDS; run++) {
			soften(soft, bursts, BURSTS_LEN, 64);
			for (position = 0; position < BURSTS_LEN; position++) {
				int value = soft[position] + (int)(next_random() % (2 * noise[i] + 1)) - noise[i];

				soft[position] = value > 127 ? 127 : value < -127 ? -127 : value;
			}
			snprintf(name, sizeof(name), "%s_noise_%d", kind, noise[i]);
			decode_record(name, soft, 0, codec, 4, SENTINEL, NO_DTX, NULL);
		}
	for (run = 0; run < SEEDS; run++) {
		memcpy(soft, clean, sizeof(soft));
		for (count = 0; count < 300; count++)
			soft[next_random() % BURSTS_LEN] = 0;
		snprintf(name, sizeof(name), "%s_erasures_300", kind);
		decode_record(name, soft, 0, codec, 4, SENTINEL, NO_DTX, NULL);
	}
	for (i = 0; i < ARRAY_SIZE(flag_values); i++) {
		memcpy(soft, clean, sizeof(soft));
		for (j = 0; j < BURSTS; j++)
			soft[FLAG(j)] = flag_values[i];
		snprintf(name, sizeof(name), "%s_stealing_flags_%zu", kind, i);
		decode_record(name, soft, 0, codec, 4, SENTINEL, NO_DTX, NULL);
	}
	/* The flags the decision doesn't read. */
	memcpy(soft, clean, sizeof(soft));
	for (j = 0; j < BURSTS; j++)
		soft[j * BURST_BITS + (j < 4 ? 57 : 58)] = -127;
	snprintf(name, sizeof(name), "%s_unused_flags", kind);
	decode_record(name, soft, 0, codec, 4, SENTINEL, NO_DTX, NULL);
}

/* Decodes one FACCH/F block in many conditions. */
static void decode_facch(const char *kind, const uint8_t *l2)
{
	static const unsigned int flips[] = { 1, 16, 48, 96 };
	static const int sums[][BURSTS] = {
		{ 0, 0, 0, 0, 0, 0, 0, 0 },	  { -1, 0, 0, 0, 0, 0, 0, 0 },
		{ 0, 0, 0, 0, 0, 0, 0, -1 },	  { 1, 0, 0, 0, 0, 0, 0, 0 },
		{ -127, 127, 0, 0, 0, 0, 0, 0 },  { -127, 126, 0, 0, 0, 0, 0, 0 },
		{ 127, 127, 127, 127, 127, 127, 127, -127 },
	};
	ubit_t bursts[BURSTS_LEN];
	sbit_t soft[BURSTS_LEN], clean[BURSTS_LEN];
	char name[80];
	size_t i, j;
	unsigned int run, count;

	snprintf(name, sizeof(name), "%s_source", kind);
	encode_record(name, l2, GSM_MACBLOCK_LEN, 0, acs_low, 4, 0, 0, bursts);
	soften(clean, bursts, BURSTS_LEN, 127);
	snprintf(name, sizeof(name), "%s_clean", kind);
	decode_record(name, clean, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	decode_record(name, clean, 1, acs_low, 4, 2, NO_DTX, NULL);
	/* FACCH resets the DTX state, whatever it was. */
	snprintf(name, sizeof(name), "%s_dtx", kind);
	decode_record(name, clean, 0, acs_low, 4, SENTINEL, AFS_SID_UPDATE, NULL);
	decode_record(name, clean, 0, acs_low, 4, SENTINEL, AFS_ONSET, NULL);
	soften(soft, bursts, BURSTS_LEN, 1);
	snprintf(name, sizeof(name), "%s_clean_1", kind);
	decode_record(name, soft, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	for (i = 0; i < ARRAY_SIZE(flips); i++)
		for (run = 0; run < SEEDS; run++) {
			memcpy(soft, clean, sizeof(soft));
			for (count = 0; count < flips[i]; count++) {
				unsigned int position = next_random() % BURSTS_LEN;

				soft[position] = -soft[position];
			}
			snprintf(name, sizeof(name), "%s_flips_%u", kind, flips[i]);
			decode_record(name, soft, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
		}
	for (i = 0; i < ARRAY_SIZE(sums); i++) {
		memcpy(soft, clean, sizeof(soft));
		for (j = 0; j < BURSTS; j++)
			soft[FLAG(j)] = sums[i][j];
		snprintf(name, sizeof(name), "%s_stealing_flags_%zu", kind, i);
		decode_record(name, soft, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	}
}

/* Puts the 16 coded in-band bits of id at c(k) for k = start + 0..3, + 8..11, + 16..19 and + 24..27. */
static void place_in_band(ubit_t *c, unsigned int start, unsigned int id)
{
	unsigned int k;

	for (k = 0; k < 16; k++)
		c[start + 8 * (k / 4) + k % 4] = ic16[id][k];
}

/* Puts the 212-bit identification marker at c(8k + start + 0..3) for k = 0..52. */
static void place_marker(ubit_t *c, unsigned int start)
{
	unsigned int k;

	for (k = 0; k < 212; k++)
		c[start + 8 * (k / 4) + k % 4] = marker[k % 9];
}

/* TS 45.003 clause 3.9.1: a SID_UPDATE, with id0 (CMC or CMR) and id1 (CMI). */
static void sid_update_coded(ubit_t *c, unsigned int id0, unsigned int id1, const ubit_t *comfort_noise)
{
	ubit_t u[49], coded[212];
	unsigned int k;

	memset(c, 0, CODED_LEN);
	place_in_band(c, 0, id0);
	place_in_band(c, 4, id1);
	memcpy(u, comfort_noise, 35);
	osmo_crc16gen_set_bits(&gsm0503_amr_crc14, u, 35, u + 35);
	if (osmo_conv_encode(&gsm0503_tch_axs_sid_update, u, coded) != 212) {
		fprintf(stderr, "SID_UPDATE coding failed\n");
		exit(EXIT_FAILURE);
	}
	for (k = 0; k < 212; k++)
		c[32 + 8 * (k / 4) + k % 4] = coded[k];
	place_marker(c, 36);
}

/* TS 45.003 clause 3.9.2: a SID_FIRST. The positions it leaves undefined stay 0. */
static void sid_first_coded(ubit_t *c, unsigned int id)
{
	memset(c, 0, CODED_LEN);
	place_in_band(c, 0, id);
	place_marker(c, 32);
}

/* TS 45.003 clause 3.9.3: an ONSET. Only c(8k + 4..7) are defined; the rest stay 0. */
static void onset_coded(ubit_t *c, unsigned int id)
{
	unsigned int k;

	memset(c, 0, CODED_LEN);
	for (k = 0; k < 228; k++)
		c[4 + 8 * (k / 4) + k % 4] = ic16[id][k % 16];
}

/*
 * Interleaves and maps a block as TCH/FS (TS 45.003 clauses 3.1.3 and 3.1.4) with its
 * stealing flags clear, writing only the bursts from first to last; the rest stay FILL.
 */
static void map_tch(ubit_t *bursts, const ubit_t *c, unsigned int first, unsigned int last)
{
	ubit_t interleaved[BURSTS * BURST_DATA_BITS], h = 0;
	unsigned int i;

	gsm0503_tch_fr_interleave(c, interleaved);
	for (i = first; i <= last; i++)
		gsm0503_tch_burst_map(&interleaved[i * BURST_DATA_BITS], &bursts[i * BURST_BITS], &h, i >> 2);
}

/* Interleaves and maps a block as SACCH (clauses 4.1.4 and 4.1.5) with its flags clear. */
static void map_sacch(ubit_t *bursts, const ubit_t *c)
{
	ubit_t interleaved[4 * BURST_DATA_BITS], h = 0;
	unsigned int i;

	gsm0503_xcch_interleave(c, interleaved);
	for (i = 0; i < 4; i++)
		gsm0503_xcch_burst_map(&interleaved[i * BURST_DATA_BITS], &bursts[i * BURST_BITS], &h, &h);
}

static void hard_to_soft(sbit_t *soft, const ubit_t *c, size_t len, int level)
{
	size_t i;

	for (i = 0; i < len; i++)
		soft[i] = c[i] ? -level : level;
}

/* Flips count distinct bits among the positions start + 8k + 0..3 that hold rounds groups. */
static void damage(sbit_t *soft, unsigned int start, unsigned int rounds, unsigned int count, int erase)
{
	uint8_t done[CODED_LEN] = { 0 };
	unsigned int n = 0;

	while (n < count) {
		unsigned int k = next_random() % (4 * rounds);
		unsigned int position = start + 8 * (k / 4) + k % 4;

		if (done[position])
			continue;
		done[position] = 1;
		soft[position] = erase ? 0 : -soft[position];
		n++;
	}
}

/* gsm0503_detect_afs_dtx_frame2() on deinterleaved blocks. */
static void detect_cases(void)
{
	ubit_t c[CODED_LEN], comfort_noise[35];
	sbit_t soft[CODED_LEN];
	unsigned int id, i, count;
	char name[80];

	for (id = 0; id < 4; id++) {
		/* The positions a block leaves undefined hold another block's bits. */
		sid_first_coded(c, id);
		hard_to_soft(soft, c, CODED_LEN, 127);
		for (i = 0; i < CODED_LEN; i++)
			if (i % 8 >= 4)
				soft[i] = (int)(next_random() % 255) - 127;
		snprintf(name, sizeof(name), "sid_first_%u", id);
		detect_record(name, soft, id);

		for (i = 0; i < 35; i++)
			comfort_noise[i] = next_random() & 1;
		sid_update_coded(c, (id + 1) % 4, id, comfort_noise);
		hard_to_soft(soft, c, CODED_LEN, 127);
		for (i = 0; i < CODED_LEN; i++)
			if (i % 8 < 4)
				soft[i] = (int)(next_random() % 255) - 127;
		snprintf(name, sizeof(name), "sid_update_%u", id);
		detect_record(name, soft, id);
		/* The window after the marker, which holds the comfort noise. */
		hard_to_soft(soft, c, CODED_LEN, 127);
		for (i = 0; i < CODED_LEN; i++)
			if (i % 8 >= 4)
				soft[i] = (int)(next_random() % 255) - 127;
		snprintf(name, sizeof(name), "sid_update_data_%u", id);
		detect_record(name, soft, -1);

		onset_coded(c, id);
		hard_to_soft(soft, c, CODED_LEN, 127);
		for (i = 0; i < CODED_LEN; i++)
			if (i % 8 < 4)
				soft[i] = (int)(next_random() % 255) - 127;
		snprintf(name, sizeof(name), "onset_%u", id);
		detect_record(name, soft, id);
	}

	/* Errors up to and over the threshold: fewer than 1/8 of the bits checked. */
	for (count = 24; count <= 28; count++) {
		sid_first_coded(c, 1);
		hard_to_soft(soft, c, CODED_LEN, 1);
		damage(soft, 32, 53, count, 0);
		snprintf(name, sizeof(name), "sid_first_errors_%u", count);
		detect_record(name, soft, 1);
		sid_first_coded(c, 1);
		hard_to_soft(soft, c, CODED_LEN, 1);
		damage(soft, 32, 53, count, 1);
		snprintf(name, sizeof(name), "sid_first_erasures_%u", count);
		detect_record(name, soft, 1);
		sid_update_coded(c, 0, 2, comfort_noise);
		hard_to_soft(soft, c, CODED_LEN, 1);
		damage(soft, 36, 53, count, 0);
		snprintf(name, sizeof(name), "sid_update_errors_%u", count);
		detect_record(name, soft, 2);
	}
	for (count = 26; count <= 30; count++) {
		onset_coded(c, 3);
		hard_to_soft(soft, c, CODED_LEN, 1);
		damage(soft, 4, 57, count, 0);
		snprintf(name, sizeof(name), "onset_errors_%u", count);
		detect_record(name, soft, 3);
	}

	memset(soft, 0, sizeof(soft));
	detect_record("all_zero", soft, -1);
	memset(soft, 127, sizeof(soft));
	detect_record("all_positive", soft, -1);
	memset(soft, -127, sizeof(soft));
	detect_record("all_negative", soft, -1);
	for (i = 0; i < 6; i++) {
		unsigned int position;

		for (position = 0; position < CODED_LEN; position++)
			soft[position] = (int)(next_random() % 255) - 127;
		detect_record("random_soft", soft, -1);
	}
}

/* Speech blocks decoded through gsm0503_detect_afs_dtx_frame2(), in a deinterleaved block. */
static void detect_speech_cases(void)
{
	uint8_t data[64];
	ubit_t bursts[BURSTS_LEN];
	sbit_t soft[BURSTS_LEN], coded[CODED_LEN], interleaved[BURSTS * BURST_DATA_BITS];
	unsigned int mode, i;

	for (mode = 0; mode < 8; mode++) {
		random_bytes(data, sizeof(data));
		memset(bursts, FILL, sizeof(bursts));
		gsm0503_tch_afs_encode(bursts, data, mode_bytes[mode], 0, acs_for(mode), 4, mode % 4, 0);
		soften(soft, bursts, BURSTS_LEN, 127);
		for (i = 0; i < BURSTS; i++)
			gsm0503_tch_burst_unmap(&interleaved[i * BURST_DATA_BITS], &soft[i * BURST_BITS], NULL, i >> 2);
		gsm0503_tch_fr_deinterleave(coded, interleaved);
		detect_record("speech", coded, -1);
	}
}

/*
 * Records what the harness built into the DTX block that the following decodes read: its
 * frame type, the in-band data id it carries (the CMI for SID_UPDATE and ONSET) and, for
 * a SID_UPDATE, the CMC or CMR as request_id and the comfort noise. Inputs, not results.
 */
static void dtx_source(enum gsm0503_amr_dtx_frames frame, int id, int request_id, const ubit_t *comfort_noise)
{
	printf("{\"kind\":\"dtx_source\",\"frame\":%u,\"id\":%d,\"request_id\":%d", frame, id, request_id);
	hex("comfort_noise", comfort_noise, comfort_noise ? 35 : 0);
	printf("}\n");
}

/* DTX blocks through gsm0503_tch_afs_decode_dtx(). */
static void decode_dtx_cases(void)
{
	static const unsigned int pairs[][2] = { { 0, 0 }, { 2, 1 }, { 1, 3 }, { 3, 2 } };
	ubit_t c[CODED_LEN], comfort_noise[35], stream[STREAM_BURSTS * BURST_BITS];
	sbit_t soft[STREAM_BURSTS * BURST_BITS];
	uint8_t dtx;
	char name[80];
	unsigned int i, pair, phase, id;

	/*
	 * A SID_UPDATE on bursts 4 to 7 of twelve: the window at burst 0 sees its marker and
	 * CMI, the window at burst 4 its comfort noise and CMC or CMR.
	 */
	for (pair = 0; pair < ARRAY_SIZE(pairs); pair++)
		for (phase = 0; phase < 2; phase++) {
			for (i = 0; i < 35; i++)
				comfort_noise[i] = next_random() & 1;
			memset(stream, FILL, sizeof(stream));
			sid_update_coded(c, pairs[pair][0], pairs[pair][1], comfort_noise);
			map_sacch(&stream[4 * BURST_BITS], c);
			soften(soft, stream, sizeof(stream), 127);
			dtx_source(AFS_SID_UPDATE, pairs[pair][1], pairs[pair][0], comfort_noise);
			snprintf(name, sizeof(name), "sid_update_marker_%u", pair);
			decode_record(name, soft, phase, acs_mixed, 4, 1, AMR_OTHER, &dtx);
			snprintf(name, sizeof(name), "sid_update_data_%u", pair);
			decode_record(name, &soft[4 * BURST_BITS], phase, acs_mixed, 4, 1, dtx, NULL);
			/* Without the marker, the comfort noise window decodes as speech. */
			snprintf(name, sizeof(name), "sid_update_data_alone_%u", pair);
			decode_record(name, &soft[4 * BURST_BITS], phase, acs_mixed, 4, 1, AMR_OTHER, NULL);
			/* Comfort noise with half its bits wrong fails its CRC. */
			snprintf(name, sizeof(name), "sid_update_data_bad_%u", pair);
			for (i = 0; i < 4 * BURST_BITS; i++)
				if (i % BURST_BITS != 57 && i % BURST_BITS != 58 && next_random() % 2 == 0)
					soft[4 * BURST_BITS + i] = -soft[4 * BURST_BITS + i];
			decode_record(name, &soft[4 * BURST_BITS], phase, acs_mixed, 4, 1, AFS_SID_UPDATE, NULL);
		}

	for (id = 0; id < 4; id++)
		for (phase = 0; phase < 2; phase++) {
			/* SID_FIRST: bursts 4 to 7 aren't sent. */
			memset(stream, FILL, sizeof(stream));
			sid_first_coded(c, id);
			map_tch(stream, c, 0, 3);
			soften(soft, stream, BURSTS_LEN, 127);
			dtx_source(AFS_SID_FIRST, id, -1, NULL);
			snprintf(name, sizeof(name), "sid_first_%u", id);
			decode_record(name, soft, phase, acs_mixed, 4, (id + 1) % 4, AMR_OTHER, NULL);

			/* ONSET: the odd bits of bursts 4 to 7, before the first speech block. */
			memset(stream, FILL, sizeof(stream));
			onset_coded(c, id);
			map_tch(stream, c, 4, 7);
			soften(soft, stream, BURSTS_LEN, 127);
			dtx_source(AFS_ONSET, id, -1, NULL);
			snprintf(name, sizeof(name), "onset_%u", id);
			decode_record(name, soft, phase, acs_mixed, 4, (id + 1) % 4, AMR_OTHER, NULL);
			decode_record(name, soft, phase, acs_mixed, 4, (id + 1) % 4, NO_DTX, NULL);
		}

	/* The same DTX blocks with a codec set smaller than the in-band data. */
	memset(stream, FILL, sizeof(stream));
	sid_first_coded(c, 3);
	map_tch(stream, c, 0, 3);
	soften(soft, stream, BURSTS_LEN, 127);
	dtx_source(AFS_SID_FIRST, 3, -1, NULL);
	decode_record("sid_first_small_acs", soft, 0, acs_mixed, 2, 0, AMR_OTHER, NULL);
	memset(stream, FILL, sizeof(stream));
	onset_coded(c, 3);
	map_tch(stream, c, 4, 7);
	soften(soft, stream, BURSTS_LEN, 127);
	dtx_source(AFS_ONSET, 3, -1, NULL);
	decode_record("onset_small_acs", soft, 0, acs_mixed, 2, 0, AMR_OTHER, NULL);
}

static void decode_cases(void)
{
	static const uint8_t bad_codec[4] = { 8, 9, 10, 255 };
	uint8_t data[64];
	ubit_t bursts[BURSTS_LEN];
	sbit_t soft[BURSTS_LEN];
	char name[24], source[32];
	unsigned int mode, i, position, run;

	for (mode = 0; mode < 8; mode++) {
		random_bytes(data, sizeof(data));
		snprintf(name, sizeof(name), "speech_%u", mode);
		decode_speech(name, data, mode_bytes[mode], acs_for(mode), mode % 4);
		snprintf(name, sizeof(name), "bfi_%u", mode);
		snprintf(source, sizeof(source), "%s_source", name);
		encode_record(source, data, 0, 0, acs_for(mode), 4, mode % 4, 0, bursts);
		soften(soft, bursts, BURSTS_LEN, 127);
		decode_record(name, soft, 0, acs_for(mode), 4, SENTINEL, NO_DTX, NULL);
	}
	for (i = 0; i < 4; i++) {
		random_bytes(data, sizeof(data));
		snprintf(name, sizeof(name), "mixed_%u", i);
		snprintf(source, sizeof(source), "%s_source", name);
		encode_record(source, data, mode_bytes[acs_mixed[i]], 0, acs_mixed, 4, i, 0, bursts);
		soften(soft, bursts, BURSTS_LEN, 127);
		decode_record(name, soft, 0, acs_mixed, 4, SENTINEL, NO_DTX, NULL);
		/* A CMR: the in-band data is i, the frame type 3 - i. */
		snprintf(name, sizeof(name), "cmr_%u", i);
		snprintf(source, sizeof(source), "%s_source", name);
		encode_record(source, data, mode_bytes[acs_mixed[3 - i]], 1, acs_mixed, 4, 3 - i, i, bursts);
		soften(soft, bursts, BURSTS_LEN, 127);
		decode_record(name, soft, 1, acs_mixed, 4, 3 - i, NO_DTX, NULL);
		decode_record(name, soft, 0, acs_mixed, 4, SENTINEL, NO_DTX, NULL);
	}

	/* In-band data beyond a codec set of two returns the in-band data. */
	random_bytes(data, sizeof(data));
	for (i = 0; i < 4; i++) {
		snprintf(name, sizeof(name), "small_acs_%u", i);
		snprintf(source, sizeof(source), "%s_source", name);
		encode_record(source, data, mode_bytes[0], 1, acs_low, 4, 0, i, bursts);
		soften(soft, bursts, BURSTS_LEN, 127);
		decode_record(name, soft, 0, acs_low, 2, SENTINEL, NO_DTX, NULL);
		decode_record(name, soft, 1, acs_low, 2, 0, NO_DTX, NULL);
		decode_record(name, soft, 0, acs_low, 2, SENTINEL, AMR_OTHER, NULL);
	}
	/* Codec numbers that aren't AMR modes. */
	decode_record("unknown_codec", soft, 0, bad_codec, 4, SENTINEL, NO_DTX, NULL);
	decode_record("unknown_codec", soft, 1, bad_codec, 4, 0, NO_DTX, NULL);

	for (i = 0; i < 2; i++) {
		random_bytes(data, sizeof(data));
		decode_facch(i ? "facch_random" : "facch", data);
	}
	/* Speech decoded with a FACCH state: the flags are clear, so it is speech. */
	random_bytes(data, sizeof(data));
	encode_record("speech_after_sid_source", data, mode_bytes[2], 0, acs_low, 4, 2, 0, bursts);
	soften(soft, bursts, BURSTS_LEN, 127);
	decode_record("speech_after_sid_update", soft, 0, acs_low, 4, SENTINEL, AFS_SID_UPDATE, NULL);
	decode_record("speech_after_sid_first", soft, 0, acs_low, 4, SENTINEL, AFS_SID_FIRST, NULL);

	memset(soft, 0, sizeof(soft));
	decode_record("all_zero", soft, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	decode_record("all_zero", soft, 0, acs_low, 4, SENTINEL, AMR_OTHER, NULL);
	memset(soft, -127, sizeof(soft));
	decode_record("all_negative", soft, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	decode_record("all_negative", soft, 0, acs_low, 4, SENTINEL, AMR_OTHER, NULL);
	for (run = 0; run < 8; run++) {
		for (position = 0; position < BURSTS_LEN; position++)
			soft[position] = (int)(next_random() % 255) - 127;
		decode_record("random_soft", soft, run & 1, acs_mixed, 4, run % 4, run < 4 ? NO_DTX : AMR_OTHER,
			      NULL);
	}
}

static void fail_upstream(const char *what)
{
	fprintf(stderr, "differs from upstream output: %s\n", what);
	exit(EXIT_FAILURE);
}

/* Reads the C string that follows a line containing marker in upstream's test source. */
static size_t upstream_string(FILE *file, const char *marker_text, char *out, size_t max)
{
	char line[1024];
	size_t len = 0;
	int found = 0;

	rewind(file);
	while (fgets(line, sizeof(line), file)) {
		char *start, *end;

		if (!found) {
			found = strstr(line, marker_text) != NULL;
			continue;
		}
		start = strchr(line, '"');
		if (!start)
			continue;
		end = strchr(start + 1, '"');
		if (!end || len + (end - start - 1) >= max)
			fail_upstream("test source layout");
		memcpy(out + len, start + 1, end - start - 1);
		len += end - start - 1;
		if (strchr(end + 1, ';') || strchr(end + 1, '}') || !strstr(marker_text, "*"))
			break;
	}
	if (!found || !len)
		fail_upstream("test source layout");
	out[len] = '\0';
	return len;
}

/* The next line of upstream's .ok output, or a failure. */
static void expect_line(FILE *ok, char *line, size_t max)
{
	do {
		if (!fgets(line, max, ok))
			fail_upstream("output ended early");
		line[strcspn(line, "\n")] = '\0';
	} while (strncmp(line, " ==>", 4) && strncmp(line, " ====>", 6));
}

/* Replays upstream's TCH/AFS cases in tests/dtx/dtx_gsm0503_test.c. */
static void replay_upstream(const char *source_path, const char *ok_path)
{
	static const char *const samples[] = {
		"char sample_afs_sid_frame[]",
		"char sample_afs_sid_update_frame[]",
		"char sample_afs_onset_frame[]",
	};
	FILE *source = fopen(source_path, "r"), *ok = fopen(ok_path, "r");
	char text[4096], line[1024], expected[1024];
	sbit_t coded[CODED_LEN], bursts[STREAM_BURSTS * BURST_BITS];
	uint8_t codec[4] = { 0, 1, 2, 3 }, data[MAX_FRAME], dtx = AMR_OTHER, ft = 0, cmr = 0;
	unsigned int i, j;
	int n_errors, n_bits_total, mode_id, rc;

	if (!source || !ok) {
		perror(source ? ok_path : source_path);
		exit(EXIT_FAILURE);
	}

	for (i = 0; i < ARRAY_SIZE(samples); i++) {
		enum gsm0503_amr_dtx_frames frame;

		if (upstream_string(source, samples[i], text, sizeof(text)) < CODED_LEN)
			fail_upstream("sample length");
		for (j = 0; j < CODED_LEN; j++)
			coded[j] = text[j] == '1' ? -127 : 127;
		mode_id = -1;
		frame = gsm0503_detect_afs_dtx_frame2(&n_errors, &n_bits_total, &mode_id, coded);
		printf("{\"kind\":\"detect\",\"case\":\"upstream\",\"in_band\":-1");
		hex("input", coded, CODED_LEN);
		printf(",\"frame\":%u,\"n_errors\":%d,\"n_bits_total\":%d,\"mode_id\":%d}\n", frame, n_errors,
		       n_bits_total, mode_id);
		snprintf(expected, sizeof(expected), " ==> %s, n_errors=%d, n_bits_total=%d, mode_id=%d",
			 gsm0503_amr_dtx_frame_name(frame), n_errors, n_bits_total, mode_id);
		expect_line(ok, line, sizeof(line));
		if (strcmp(line, expected))
			fail_upstream("AFS DTX detection");
	}
	/* The six HR detection lines are for the AHS harness. */
	for (i = 0; i < 6; i++)
		expect_line(ok, line, sizeof(line));

	upstream_string(source, "const char *afs_sid_update", text, sizeof(text));
	memset(bursts, 0, sizeof(bursts));
	if (osmo_hexparse(text, (uint8_t *)&bursts[4 * BURST_BITS], 8 * BURST_BITS) != 4 * BURST_BITS)
		fail_upstream("AFS SID_UPDATE sample");
	for (i = 0; i < 2; i++) {
		uint8_t dtx_in = dtx;

		/* Upstream starts each call with both at 0. */
		ft = 0;
		cmr = 0;
		memset(data, FILL, sizeof(data));
		rc = gsm0503_tch_afs_decode_dtx(data, &bursts[4 * BURST_BITS * i], 0, codec, 4, &ft, &cmr, &n_errors,
						&n_bits_total, &dtx);
		printf("{\"kind\":\"decode\",\"case\":\"upstream\",\"codec_mode_req\":0");
		hex("codec", codec, 4);
		printf(",\"ft_in\":%u,\"cmr_in\":%u,\"dtx_in\":%u", 0, 0, dtx_in);
		hex("input", &bursts[4 * BURST_BITS * i], BURSTS_LEN);
		printf(",\"rc\":%d,\"ft\":%u,\"cmr\":%u,\"dtx\":%u,\"n_errors\":%d,\"n_bits_total\":%d", rc, ft, cmr,
		       dtx, n_errors, n_bits_total);
		/* Upstream decodes into a larger buffer; FILL past the frame shows what was written. */
		{
			uint8_t recorded[MAX_FRAME + GUARD];

			memset(recorded, FILL, sizeof(recorded));
			memcpy(recorded, data, sizeof(data));
			hex("data", recorded, sizeof(recorded));
		}
		printf("}\n");
		snprintf(expected, sizeof(expected), " ==> gsm0503_tch_afs_decode_dtx() yields '%s' (rc=%d, BER %d/%d)",
			 gsm0503_amr_dtx_frame_name(dtx), rc, n_errors, n_bits_total);
		expect_line(ok, line, sizeof(line));
		if (strcmp(line, expected))
			fail_upstream("AFS SID_UPDATE decode");
		if (rc > 0) {
			snprintf(expected, sizeof(expected), " ====> tch_data[] = { %s }", osmo_hexdump_nospc(data, rc));
			expect_line(ok, line, sizeof(line));
			if (strcmp(line, expected))
				fail_upstream("AFS SID_UPDATE data");
		}
	}
	/* Three AHS SID_UPDATE windows, one with data. */
	for (i = 0; i < 4; i++)
		expect_line(ok, line, sizeof(line));

	/* FACCH/F tagging: every stealing flag set on otherwise unknown bursts. */
	memset(bursts, 0, sizeof(bursts));
	for (i = 0; i < BURSTS; i++)
		bursts[i * BURST_BITS + (i >> 2 ? 57 : 58)] = -127;
	dtx = AFS_SID_UPDATE;
	decode_record("upstream_facch", bursts, 0, codec, 4, 0, AFS_SID_UPDATE, NULL);
	ft = 0;
	cmr = 0;
	rc = gsm0503_tch_afs_decode_dtx(data, bursts, 0, codec, 4, &ft, &cmr, &n_errors, &n_bits_total, &dtx);
	snprintf(expected, sizeof(expected), " ==> gsm0503_tch_afs_decode_dtx() yields '%s' (rc=%d, BER %d/%d)",
		 gsm0503_amr_dtx_frame_name(dtx), rc, n_errors, n_bits_total);
	expect_line(ok, line, sizeof(line));
	if (strcmp(line, expected) || dtx != AMR_OTHER)
		fail_upstream("FACCH/F tagging");
	fclose(source);
	fclose(ok);
}

int main(int argc, char **argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: %s dtx_gsm0503_test.c dtx_gsm0503_test.ok\n", argv[0]);
		return EXIT_FAILURE;
	}
#ifdef TCH_AFS_BACKEND
	osmo_conv_init();
	FORCE(TCH_AFS_BACKEND);
#endif
	seed = 0x05032f05;

	printf("{\"schema\":\"gsm0503-tch-afs-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	tables();
	replay_upstream(argv[1], argv[2]);
	encode_cases();
	decode_cases();
	detect_cases();
	detect_speech_cases();
	decode_dtx_cases();
	return EXIT_SUCCESS;
}
