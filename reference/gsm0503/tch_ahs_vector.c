/*
 * Reference harness for libosmocoding's GSM 05.03 TCH/AHS (AMR half rate) coding and
 * TCH/AHS DTX frame detection.
 *
 * Calls the public API directly and writes NDJSON: a metadata line, then one record per
 * table or call. The arguments are upstream's tests/dtx/dtx_gsm0503_test.c and
 * dtx_gsm0503_test.ok; the TCH/AHS cases of that test are replayed and the run fails if
 * a result differs from the .ok file.
 *
 * libosmocoding has no encoder for the DTX frames (SID_UPDATE, SID_UPDATE_INH,
 * SID_FIRST_P1, SID_FIRST_P2, SID_FIRST_INH and ONSET). The harness builds those inputs
 * from the layouts in 3GPP TS 45.003 clause 3.10, using the library's own CRC,
 * convolutional code, interleaver and burst mapping. They are inputs only: every
 * recorded result comes from a call into the library.
 *
 * gsm0503_tch_ahs_decode_dtx() passes its 228-bit block to the DTX detector, whose
 * SID_FIRST_INH and SID_UPDATE_INH checks read up to bit 455: the rest of a local array
 * that the decoder never writes. Before each decode the harness clears the stack below it,
 * so those reads see 0 and the fixture is reproducible. With --uninitialized it instead
 * shows that the result depends on that memory.
 *
 * Building with -DTCH_AHS_BACKEND=gen, sse or sse_avx replaces the library's decoder
 * with the unchanged pinned source, forced to that backend. The runner uses this only to
 * compare backends. Fixtures come from the linked library.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#include <stdint.h>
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

#ifdef TCH_AHS_BACKEND
#include "conv_acc.c"
#define FORCE_(simd) INIT_POINTERS(simd)
#define FORCE(simd) FORCE_(simd)
#endif

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define BURST_BITS 116
#define BURST_DATA_BITS 114
/* A decode reads six bursts: four for speech, six for FACCH/H. */
#define BURSTS 6
#define BURSTS_LEN (BURSTS * BURST_BITS)
#define STREAM_BURSTS 12
#define BLOCK_LEN 228
#define DETECT_LEN 456
#define MAX_FRAME 31
#define GUARD 4
#define FILL 0xa5
#define SEEDS 2
#define NO_DTX -1
/* Written before a decode into the outputs the call may leave alone. */
#define SENTINEL 0xee
#define MODE_ID_SENTINEL 99
#define HL 57
#define HU 58
/* The FACCH/H flags: hu(B) of bursts 0 to 3, then hl(B) of bursts 2 to 5. */
#define FACCH_FLAG(i) ((i) < 4 ? (i) * BURST_BITS + HU : ((i) - 2) * BURST_BITS + HL)
/* A speech block's flags: hu(B) of bursts 0 and 1, hl(B) of bursts 2 and 3. */
#define SPEECH_FLAG(i) ((i) * BURST_BITS + ((i) < 2 ? HU : HL))
/* How much stack the decoder's locals can use, cleared before each decode. */
#define SCRUB_BYTES 16384

/* Indexed by AMR mode: 0 is 4.75 kbit/s, 7 is 12.2 kbit/s. TCH/AHS carries 0 to 5. */
static const int mode_bits[8] = { 95, 103, 118, 134, 148, 159, 204, 244 };
static const int mode_bytes[8] = { 12, 13, 15, 17, 19, 20, 26, 31 };
#define AHS_MODES 6

/* Active codec sets used throughout: together they reach every AHS mode at every index. */
static const uint8_t acs_low[4] = { 0, 1, 2, 3 };
static const uint8_t acs_high[4] = { 2, 3, 4, 5 };
static const uint8_t acs_mixed[4] = { 5, 3, 1, 0 };

/*
 * TS 45.003 clause 3.10 table: in-band data for SID, RATSCCH and ONSET frames, ic(0)
 * first. The table lists ic(15) first; these are its rows reversed.
 */
static const ubit_t ic16[4][16] = {
	{ 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 1, 0 },
	{ 0, 0, 0, 1, 1, 1, 0, 1, 0, 1, 1, 1, 1, 1, 0, 0 },
	{ 1, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1 },
	{ 0, 0, 1, 0, 1, 0, 1, 1, 1, 0, 1, 0, 0, 1, 1, 1 },
};
/*
 * The identification markers' 9-bit sequences: marker_1 for SID_UPDATE (clause 3.10.1.3)
 * and SID_FIRST_INH (3.10.5.2), marker_0 for SID_UPDATE_INH (3.10.2.2) and SID_FIRST_P1
 * (3.10.3.2).
 */
static const ubit_t marker_0[9] = { 0, 1, 0, 0, 1, 1, 1, 1, 0 };
static const ubit_t marker_1[9] = { 1, 0, 1, 1, 0, 0, 0, 0, 1 };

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

/* Fills the stack below the caller, where the decoder's locals will be. */
static void __attribute__((noinline)) scrub_stack(const uint8_t *pattern, size_t period, size_t phase)
{
	volatile uint8_t area[SCRUB_BYTES];
	size_t i;

	for (i = 0; i < sizeof(area); i++)
		area[i] = pattern[((uintptr_t)&area[i] + phase) % period];
}

static void clear_stack(void)
{
	static const uint8_t zero = 0;

	scrub_stack(&zero, 1, 0);
}

static void tables(void)
{
	unsigned int i, j;

	printf("{\"kind\":\"table\",\"name\":\"gsm0503_ahs_ic_ubit\",\"values\":\"");
	for (i = 0; i < 4; i++)
		for (j = 0; j < 4; j++)
			printf("%s%u", i || j ? " " : "", gsm0503_ahs_ic_ubit[i][j]);
	printf("\"}\n");
	printf("{\"kind\":\"table\",\"name\":\"gsm0503_ahs_ic_sbit\",\"values\":\"");
	for (i = 0; i < 4; i++)
		for (j = 0; j < 4; j++)
			printf("%s%d", i || j ? " " : "", gsm0503_ahs_ic_sbit[i][j]);
	printf("\"}\n");
}

/* Encodes into bursts that start as FILL and records the call. */
static int encode_record(const char *name, const uint8_t *data, int len, int codec_mode_req, const uint8_t *codec,
			 int codecs, uint8_t ft, uint8_t cmr, ubit_t *bursts)
{
	ubit_t recorded[BURSTS_LEN + GUARD];
	int rc;

	memset(recorded, FILL, sizeof(recorded));
	rc = gsm0503_tch_ahs_encode(recorded, data, len, codec_mode_req, codec, codecs, ft, cmr);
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

/*
 * Whether the FACCH/H stealing flags lean another way with all eight than with the
 * seven that C reads, which leave out hl(B) of burst 5. This classifies an input; it
 * decides no result.
 */
static int flags_disagree(const sbit_t *soft)
{
	int seven = 0, i;

	for (i = 0; i < 7; i++)
		seven += soft[FACCH_FLAG(i)];
	return (seven < 0) != (seven + soft[FACCH_FLAG(7)] < 0);
}

/*
 * Decodes with gsm0503_tch_ahs_decode(), or gsm0503_tch_ahs_decode_dtx() when dtx_in
 * isn't NO_DTX, after clearing the stack. Where a FACCH/H can start and the flags
 * disagree, it first decodes the same bursts where none can, so C's speech decode of them
 * is recorded too.
 */
static int decode_record(const char *name, const sbit_t *soft, int odd, int codec_mode_req, const uint8_t *codec,
			 int codecs, uint8_t ft_in, int dtx_in, uint8_t *dtx_out)
{
	uint8_t data[MAX_FRAME + GUARD], codec_copy[8];
	uint8_t ft = ft_in, cmr = SENTINEL, dtx = dtx_in;
	int n_errors = -1, n_bits_total = -1, rc;

	if (!odd && flags_disagree(soft))
		decode_record(name, soft, 1, codec_mode_req, codec, codecs, ft_in, dtx_in, NULL);

	memset(data, FILL, sizeof(data));
	/* Past the codec set, SENTINEL shows a read beyond it. */
	memset(codec_copy, SENTINEL, sizeof(codec_copy));
	memcpy(codec_copy, codec, codecs);
	clear_stack();
	if (dtx_in == NO_DTX)
		rc = gsm0503_tch_ahs_decode(data, soft, odd, codec_mode_req, codec_copy, codecs, &ft, &cmr, &n_errors,
					    &n_bits_total);
	else
		rc = gsm0503_tch_ahs_decode_dtx(data, soft, odd, codec_mode_req, codec_copy, codecs, &ft, &cmr,
						&n_errors, &n_bits_total, &dtx);
	printf("{\"kind\":\"decode\",\"case\":\"%s\",\"odd\":%d,\"codec_mode_req\":%d", name, odd, codec_mode_req);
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
 * The detector takes 456 soft bits, but a TCH/AHS block has 228; the harness passes the
 * block followed by 228 zeros (unknown bits). in_band is the in-band data the harness put
 * in the block where its frame type carries one, or -1: an input, not a result.
 */
static void detect_record(const char *name, const sbit_t *block, int in_band)
{
	int n_errors = -1, n_bits_total = -1, mode_id = MODE_ID_SENTINEL;
	enum gsm0503_amr_dtx_frames frame;
	sbit_t coded[DETECT_LEN] = { 0 };

	memcpy(coded, block, BLOCK_LEN);
	frame = gsm0503_detect_ahs_dtx_frame2(&n_errors, &n_bits_total, &mode_id, coded);
	printf("{\"kind\":\"detect\",\"case\":\"%s\",\"in_band\":%d", name, in_band);
	hex("input", coded, DETECT_LEN);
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
		else if (bit == HL || bit == HU)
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

static uint8_t ft_for(unsigned int mode)
{
	return mode < 4 ? mode : mode - 2;
}

static void encode_cases(void)
{
	static const uint8_t full_codec[4] = { 4, 5, 6, 7 };
	static const uint8_t bad_codec[4] = { 8, 1, 2, 3 };
	uint8_t data[64];
	char name[80];
	unsigned int mode, bit, id, i;

	/* Every bit of every mode. The in-band data, sent as a CMR, cycles with the bit. */
	for (mode = 0; mode < AHS_MODES; mode++)
		for (bit = 0; bit < (unsigned int)mode_bits[mode]; bit++) {
			memset(data, 0, sizeof(data));
			data[bit / 8] = 0x80 >> (bit % 8);
			snprintf(name, sizeof(name), "walking_bit_%u", mode);
			encode_record(name, data, mode_bytes[mode], 1, acs_for(mode), 4, ft_for(mode), bit % 4, NULL);
		}
	for (mode = 0; mode < AHS_MODES; mode++) {
		snprintf(name, sizeof(name), "random_%u", mode);
		for (id = 0; id < 4; id++) {
			random_bytes(data, sizeof(data));
			encode_record(name, data, mode_bytes[mode], 1, acs_for(mode), 4, ft_for(mode), id, NULL);
		}
		/* As a CMI: the in-band data is the frame type. */
		random_bytes(data, sizeof(data));
		encode_record(name, data, mode_bytes[mode], 0, acs_for(mode), 4, ft_for(mode), SENTINEL, NULL);
		snprintf(name, sizeof(name), "bfi_%u", mode);
		encode_record(name, data, 0, 0, acs_for(mode), 4, ft_for(mode), 0, NULL);
		encode_record(name, data, 0, 1, acs_for(mode), 4, ft_for(mode), 3 - mode % 4, NULL);
		snprintf(name, sizeof(name), "invalid_length_%u", mode);
		encode_record(name, data, mode_bytes[mode] - 1, 0, acs_for(mode), 4, ft_for(mode), 0, NULL);
		encode_record(name, data, mode_bytes[mode] + 1, 0, acs_for(mode), 4, ft_for(mode), 0, NULL);
	}
	for (i = 0; i < 4; i++) {
		random_bytes(data, sizeof(data));
		encode_record("mixed_acs", data, mode_bytes[acs_mixed[i]], 0, acs_mixed, 4, i, 0, NULL);
		random_bytes(data, sizeof(data));
		encode_record("random_facch", data, GSM_MACBLOCK_LEN, 0, acs_low, 4, i, 0, NULL);
	}
	/* TCH/AHS has no 10.2 or 12.2 kbit/s mode: C rejects them, as frames and as bad frames. */
	for (i = 2; i < 4; i++) {
		random_bytes(data, sizeof(data));
		encode_record("full_rate_mode", data, mode_bytes[full_codec[i]], 0, full_codec, 4, i, 0, NULL);
		encode_record("full_rate_mode", data, 0, 0, full_codec, 4, i, 0, NULL);
	}
	/* FACCH is encoded before the frame type and in-band data are checked. */
	encode_record("facch_invalid_ft", data, GSM_MACBLOCK_LEN, 0, acs_low, 4, 9, 9, NULL);
	encode_record("facch_full_rate_mode", data, GSM_MACBLOCK_LEN, 0, full_codec, 4, 3, 0, NULL);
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
	encode_record("ft_out_of_range", data, mode_bytes[4], 0, data + 32, 8, 6, 0, NULL);
	/* A codec number that isn't an AMR mode. */
	encode_record("unknown_codec", data, mode_bytes[0], 0, bad_codec, 4, 0, 0, NULL);
}

/* Decodes one speech block in many conditions. */
static void decode_speech(const char *kind, const uint8_t *data, int len, const uint8_t *codec, uint8_t ft)
{
	static const int levels[] = { 127, 64, 8, 1 };
	static const unsigned int erased[][BURSTS] = {
		{ 1, 0, 0, 0, 0, 0 }, { 0, 0, 0, 1, 0, 0 }, { 1, 1, 0, 0, 0, 0 },
		{ 0, 0, 1, 1, 0, 0 }, { 0, 0, 0, 0, 1, 1 },
	};
	static const unsigned int flips[] = { 1, 8, 32, 64 };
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
		decode_record(name, soft, 0, 0, codec, 4, SENTINEL, NO_DTX, NULL);
	}
	/* Where no FACCH/H can start. */
	snprintf(name, sizeof(name), "%s_odd", kind);
	decode_record(name, clean, 1, 0, codec, 4, SENTINEL, NO_DTX, NULL);
	/* The block's in-band data read as a CMR: the frame type comes from ft. */
	snprintf(name, sizeof(name), "%s_cmr_phase", kind);
	decode_record(name, clean, 0, 1, codec, 4, ft, NO_DTX, NULL);
	decode_record(name, clean, 0, 1, codec, 4, (ft + 1) % 4, NO_DTX, NULL);
	snprintf(name, sizeof(name), "%s_dtx", kind);
	decode_record(name, clean, 0, 0, codec, 4, SENTINEL, AMR_OTHER, NULL);
	decode_record(name, clean, 0, 1, codec, 4, ft, AHS_ONSET, NULL);
	for (i = 0; i < ARRAY_SIZE(erased); i++) {
		memcpy(soft, clean, sizeof(soft));
		for (j = 0; j < BURSTS; j++)
			if (erased[i][j])
				memset(soft + j * BURST_BITS, 0, BURST_BITS);
		snprintf(name, sizeof(name), "%s_erased_bursts_%zu", kind, i);
		decode_record(name, soft, 0, 0, codec, 4, SENTINEL, NO_DTX, NULL);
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
			decode_record(name, soft, 0, 0, codec, 4, SENTINEL, NO_DTX, NULL);
		}
	for (i = 0; i < ARRAY_SIZE(noise); i++)
		for (run = 0; run < SEEDS; run++) {
			soften(soft, bursts, BURSTS_LEN, 64);
			for (position = 0; position < BURSTS_LEN; position++) {
				int value = soft[position] + (int)(next_random() % (2 * noise[i] + 1)) - noise[i];

				soft[position] = value > 127 ? 127 : value < -127 ? -127 : value;
			}
			snprintf(name, sizeof(name), "%s_noise_%d", kind, noise[i]);
			decode_record(name, soft, 0, 0, codec, 4, SENTINEL, NO_DTX, NULL);
		}
	for (run = 0; run < SEEDS; run++) {
		memcpy(soft, clean, sizeof(soft));
		for (count = 0; count < 200; count++)
			soft[next_random() % BURSTS_LEN] = 0;
		snprintf(name, sizeof(name), "%s_erasures_200", kind);
		decode_record(name, soft, 0, 0, codec, 4, SENTINEL, NO_DTX, NULL);
	}
	for (i = 0; i < ARRAY_SIZE(flag_values); i++) {
		memcpy(soft, clean, sizeof(soft));
		for (j = 0; j < 4; j++)
			soft[SPEECH_FLAG(j)] = flag_values[i];
		snprintf(name, sizeof(name), "%s_stealing_flags_%zu", kind, i);
		decode_record(name, soft, 0, 0, codec, 4, SENTINEL, NO_DTX, NULL);
	}
	/* Every FACCH/H flag set on a speech block. */
	memcpy(soft, clean, sizeof(soft));
	for (j = 0; j < 8; j++)
		soft[FACCH_FLAG(j)] = -127;
	snprintf(name, sizeof(name), "%s_facch_flags", kind);
	decode_record(name, soft, 0, 0, codec, 4, SENTINEL, NO_DTX, NULL);
	decode_record(name, soft, 1, 0, codec, 4, SENTINEL, NO_DTX, NULL);
}

/* Decodes one FACCH/H block in many conditions. */
static void decode_facch(const char *kind, const uint8_t *l2)
{
	static const unsigned int flips[] = { 1, 16, 48, 96 };
	/* The flags in FACCH_FLAG order; the last is hl(B) of burst 5. */
	static const int sums[][8] = {
		{ 0, 0, 0, 0, 0, 0, 0, 0 },	   { -1, 0, 0, 0, 0, 0, 0, 0 },
		{ 0, 0, 0, 0, 0, 0, 0, -1 },	   { 1, 0, 0, 0, 0, 0, 0, 0 },
		{ -127, 127, 0, 0, 0, 0, 0, 0 },   { -127, 126, 0, 0, 0, 0, 0, 0 },
		{ 127, 127, 127, 127, 127, 127, 127, -127 },
		{ -1, -1, -1, -1, -1, -1, -1, 127 }, { 1, 1, 1, 1, 1, 1, -5, -127 },
		{ -127, -127, -127, 127, 127, 127, 0, -127 }, { -127, -127, -127, -127, 127, 127, 127, 127 },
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
	decode_record(name, clean, 0, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	decode_record(name, clean, 0, 1, acs_low, 4, 2, NO_DTX, NULL);
	/* Where no FACCH/H can start, the block decodes as speech. */
	snprintf(name, sizeof(name), "%s_odd", kind);
	decode_record(name, clean, 1, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	/* FACCH resets the DTX state, whatever it was. */
	snprintf(name, sizeof(name), "%s_dtx", kind);
	decode_record(name, clean, 0, 0, acs_low, 4, SENTINEL, AHS_SID_UPDATE, NULL);
	decode_record(name, clean, 0, 0, acs_low, 4, SENTINEL, AHS_SID_FIRST_P1, NULL);
	soften(soft, bursts, BURSTS_LEN, 1);
	snprintf(name, sizeof(name), "%s_clean_1", kind);
	decode_record(name, soft, 0, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	for (i = 0; i < ARRAY_SIZE(flips); i++)
		for (run = 0; run < SEEDS; run++) {
			memcpy(soft, clean, sizeof(soft));
			for (count = 0; count < flips[i]; count++) {
				unsigned int position = next_random() % BURSTS_LEN;

				soft[position] = -soft[position];
			}
			snprintf(name, sizeof(name), "%s_flips_%u", kind, flips[i]);
			decode_record(name, soft, 0, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
		}
	for (i = 0; i < ARRAY_SIZE(sums); i++) {
		memcpy(soft, clean, sizeof(soft));
		for (j = 0; j < 8; j++)
			soft[FACCH_FLAG(j)] = sums[i][j];
		snprintf(name, sizeof(name), "%s_stealing_flags_%zu", kind, i);
		decode_record(name, soft, 0, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	}
}

/* The identification marker's bit for c(k), k >= 16: IM(k - 16), repeating every nine. */
static ubit_t marker_bit(const ubit_t *marker, unsigned int k)
{
	return marker[(k - 16) % 9];
}

/*
 * The first 228 coded bits of a block whose in-band data is id, followed by a marker:
 * even_marker at the even positions and odd_marker at the odd ones. SID_UPDATE and
 * SID_FIRST_P1 use one marker at both; a window with an INH frame sees the inhibited
 * frame's marker at the even positions and the INH marker at the odd ones.
 */
static void marked_block(ubit_t *c, unsigned int id, const ubit_t *even_marker, const ubit_t *odd_marker)
{
	unsigned int k;

	for (k = 0; k < 16; k++)
		c[k] = ic16[id][k];
	for (k = 16; k < BLOCK_LEN; k++)
		c[k] = marker_bit(k % 2 ? odd_marker : even_marker, k);
}

/* TS 45.003 clause 3.10.1: a SID_UPDATE, with id0 (CMC or CMR) and id1 (CMI). */
static void sid_update_coded(ubit_t *c, unsigned int id0, unsigned int id1, const ubit_t *comfort_noise)
{
	ubit_t u[49];
	unsigned int k;

	marked_block(c, id1, marker_1, marker_1);
	for (k = 0; k < 16; k++)
		c[BLOCK_LEN + k] = ic16[id0][k];
	memcpy(u, comfort_noise, 35);
	osmo_crc16gen_set_bits(&gsm0503_amr_crc14, u, 35, u + 35);
	if (osmo_conv_encode(&gsm0503_tch_axs_sid_update, u, c + BLOCK_LEN + 16) != 212) {
		fprintf(stderr, "SID_UPDATE coding failed\n");
		exit(EXIT_FAILURE);
	}
}

/* TS 45.003 clauses 3.10.4.1 and 3.10.6.1: id's code word repeated at every other bit from start. */
static void repeated_block(ubit_t *c, unsigned int id, unsigned int start)
{
	unsigned int k;

	memset(c, 0, BLOCK_LEN);
	for (k = 0; k < 114; k++)
		c[2 * k + start] = ic16[id][k % 16];
}

/*
 * Interleaves 228 coded bits as TCH/HS (TS 45.003 clause 3.2.3) and maps the parts that
 * go to bursts first to last of the four, each with its stealing flag clear (clause
 * 3.2.4). Bursts 0 and 1 take even data bits, 2 and 3 odd ones; with swap, as the second
 * half of a SID_UPDATE (clause 3.10.1.4), bursts 0 and 1 take the odd ones and 2 and 3 the
 * even ones.
 */
static void map_tch(ubit_t *bursts, const ubit_t *c, unsigned int first, unsigned int last, int swap)
{
	ubit_t interleaved[4 * BURST_DATA_BITS], h = 0;
	unsigned int b;

	gsm0503_tch_hr_interleave(c, interleaved);
	for (b = first; b <= last; b++) {
		unsigned int burst = swap ? (b + 2) % 4 : b;

		gsm0503_tch_burst_map(&interleaved[b * BURST_DATA_BITS], &bursts[burst * BURST_BITS], &h, b >> 1);
	}
}

static void hard_to_soft(sbit_t *soft, const ubit_t *c, size_t len, int level)
{
	size_t i;

	for (i = 0; i < len; i++)
		soft[i] = c[i] ? -level : level;
}

/* Flips or erases count distinct bits among the positions from start, every step-th, n of them. */
static void damage(sbit_t *soft, unsigned int start, unsigned int step, unsigned int n, unsigned int count, int erase)
{
	uint8_t done[BLOCK_LEN] = { 0 };
	unsigned int changed = 0;

	while (changed < count) {
		unsigned int position = start + step * (next_random() % n);

		if (done[position])
			continue;
		done[position] = 1;
		soft[position] = erase ? 0 : -soft[position];
		changed++;
	}
}

/* Random soft bits at the positions from start, every other one. */
static void randomize_alternate(sbit_t *soft, unsigned int start)
{
	unsigned int k;

	for (k = start; k < BLOCK_LEN; k += 2)
		soft[k] = (int)(next_random() % 255) - 127;
}

/* gsm0503_detect_ahs_dtx_frame2() on deinterleaved blocks. */
static void detect_cases(void)
{
	ubit_t c[2 * BLOCK_LEN], comfort_noise[35];
	sbit_t soft[BLOCK_LEN];
	unsigned int id, i, count;
	char name[80];

	for (id = 0; id < 4; id++) {
		for (i = 0; i < 35; i++)
			comfort_noise[i] = next_random() & 1;
		sid_update_coded(c, (id + 1) % 4, id, comfort_noise);
		hard_to_soft(soft, c, BLOCK_LEN, 127);
		snprintf(name, sizeof(name), "sid_update_%u", id);
		detect_record(name, soft, id);

		marked_block(c, id, marker_0, marker_0);
		hard_to_soft(soft, c, BLOCK_LEN, 127);
		snprintf(name, sizeof(name), "sid_first_p1_%u", id);
		detect_record(name, soft, id);

		/* The odd positions hold the next block's bits. */
		repeated_block(c, id, 0);
		hard_to_soft(soft, c, BLOCK_LEN, 127);
		randomize_alternate(soft, 1);
		snprintf(name, sizeof(name), "sid_first_p2_%u", id);
		detect_record(name, soft, id);

		/* The even positions hold the previous block's bits. */
		repeated_block(c, id, 1);
		hard_to_soft(soft, c, BLOCK_LEN, 127);
		randomize_alternate(soft, 0);
		snprintf(name, sizeof(name), "onset_%u", id);
		detect_record(name, soft, id);

		marked_block(c, id, marker_0, marker_1);
		hard_to_soft(soft, c, BLOCK_LEN, 127);
		snprintf(name, sizeof(name), "sid_first_inh_%u", id);
		detect_record(name, soft, id);

		marked_block(c, id, marker_1, marker_0);
		hard_to_soft(soft, c, BLOCK_LEN, 127);
		snprintf(name, sizeof(name), "sid_update_inh_%u", id);
		detect_record(name, soft, id);
	}

	/* Errors up to and over the threshold: fewer than 1/8 of the bits checked. */
	for (count = 24; count <= 28; count++) {
		marked_block(c, 1, marker_1, marker_1);
		hard_to_soft(soft, c, BLOCK_LEN, 1);
		damage(soft, 16, 1, 212, count, 0);
		snprintf(name, sizeof(name), "sid_update_errors_%u", count);
		detect_record(name, soft, 1);
		marked_block(c, 2, marker_0, marker_0);
		hard_to_soft(soft, c, BLOCK_LEN, 1);
		damage(soft, 16, 1, 212, count, 1);
		snprintf(name, sizeof(name), "sid_first_p1_erasures_%u", count);
		detect_record(name, soft, 2);
		marked_block(c, 3, marker_0, marker_1);
		hard_to_soft(soft, c, BLOCK_LEN, 1);
		damage(soft, 16, 1, 212, count, 0);
		snprintf(name, sizeof(name), "sid_first_inh_errors_%u", count);
		detect_record(name, soft, 3);
	}
	for (count = 12; count <= 15; count++) {
		repeated_block(c, 3, 0);
		hard_to_soft(soft, c, BLOCK_LEN, 1);
		damage(soft, 0, 2, 114, count, 0);
		snprintf(name, sizeof(name), "sid_first_p2_errors_%u", count);
		detect_record(name, soft, 3);
		repeated_block(c, 2, 1);
		hard_to_soft(soft, c, BLOCK_LEN, 1);
		damage(soft, 1, 2, 114, count, 0);
		snprintf(name, sizeof(name), "onset_errors_%u", count);
		detect_record(name, soft, 2);
	}

	memset(soft, 0, sizeof(soft));
	detect_record("all_zero", soft, -1);
	memset(soft, 127, sizeof(soft));
	detect_record("all_positive", soft, -1);
	memset(soft, -127, sizeof(soft));
	detect_record("all_negative", soft, -1);
	for (i = 0; i < 6; i++) {
		unsigned int position;

		for (position = 0; position < BLOCK_LEN; position++)
			soft[position] = (int)(next_random() % 255) - 127;
		detect_record("random_soft", soft, -1);
	}
}

/* Speech blocks of each mode through gsm0503_detect_ahs_dtx_frame2(), deinterleaved. */
static void detect_speech_cases(void)
{
	uint8_t data[64];
	ubit_t bursts[BURSTS_LEN];
	sbit_t soft[BURSTS_LEN], coded[BLOCK_LEN], interleaved[4 * BURST_DATA_BITS];
	unsigned int mode, i;

	for (mode = 0; mode < AHS_MODES; mode++) {
		random_bytes(data, sizeof(data));
		memset(bursts, FILL, sizeof(bursts));
		gsm0503_tch_ahs_encode(bursts, data, mode_bytes[mode], 0, acs_for(mode), 4, ft_for(mode), 0);
		soften(soft, bursts, BURSTS_LEN, 127);
		for (i = 0; i < 4; i++)
			gsm0503_tch_burst_unmap(&interleaved[i * BURST_DATA_BITS], &soft[i * BURST_BITS], NULL, i >> 1);
		gsm0503_tch_hr_deinterleave(coded, interleaved);
		detect_record("speech", coded, -1);
	}
}

/*
 * Records what the harness built into the DTX block that the following decodes read: its
 * frame type, the in-band data id it carries (the CMI for SID_UPDATE, SID_UPDATE_INH and
 * ONSET) and, for a SID_UPDATE, the CMC or CMR as request_id and the comfort noise.
 * Inputs, not results.
 */
static void dtx_source(enum gsm0503_amr_dtx_frames frame, int id, int request_id, const ubit_t *comfort_noise)
{
	printf("{\"kind\":\"dtx_source\",\"frame\":%u,\"id\":%d,\"request_id\":%d", frame, id, request_id);
	hex("comfort_noise", comfort_noise, comfort_noise ? 35 : 0);
	printf("}\n");
}

/* Speech with frame type 2 in the window at burst 2 of the stream, after a DTX block. */
static void speech_after(ubit_t *stream)
{
	uint8_t data[64];

	random_bytes(data, sizeof(data));
	if (gsm0503_tch_ahs_encode(&stream[2 * BURST_BITS], data, mode_bytes[acs_mixed[2]], 0, acs_mixed, 4, 2, 0)
	    != 0) {
		fprintf(stderr, "encoding failed\n");
		exit(EXIT_FAILURE);
	}
}

/* DTX blocks through gsm0503_tch_ahs_decode_dtx(). */
static void decode_dtx_cases(void)
{
	static const unsigned int pairs[][2] = { { 0, 0 }, { 2, 1 }, { 1, 3 }, { 3, 2 } };
	ubit_t c[2 * BLOCK_LEN], comfort_noise[35], stream[STREAM_BURSTS * BURST_BITS];
	sbit_t soft[STREAM_BURSTS * BURST_BITS];
	char name[80];
	unsigned int i, pair, phase, id;

	/*
	 * A SID_UPDATE on bursts 0 to 3, all of their data bits: the window at burst 0 holds
	 * all of it, the window at burst 2 half of it.
	 */
	for (pair = 0; pair < ARRAY_SIZE(pairs); pair++)
		for (phase = 0; phase < 2; phase++) {
			for (i = 0; i < 35; i++)
				comfort_noise[i] = next_random() & 1;
			memset(stream, FILL, sizeof(stream));
			sid_update_coded(c, pairs[pair][0], pairs[pair][1], comfort_noise);
			map_tch(stream, c, 0, 3, 0);
			map_tch(stream, c + BLOCK_LEN, 0, 3, 1);
			soften(soft, stream, sizeof(stream), 127);
			dtx_source(AHS_SID_UPDATE, pairs[pair][1], pairs[pair][0], comfort_noise);
			snprintf(name, sizeof(name), "sid_update_%u", pair);
			decode_record(name, soft, 0, phase, acs_mixed, 4, 1, AMR_OTHER, NULL);
			snprintf(name, sizeof(name), "sid_update_after_%u", pair);
			decode_record(name, &soft[2 * BURST_BITS], 1, phase, acs_mixed, 4, 1, AHS_SID_UPDATE_CN, NULL);
			/* Comfort noise with half of its bits wrong fails its CRC. */
			for (i = 0; i < 4 * BURST_BITS; i++)
				if (i % BURST_BITS != HL && i % BURST_BITS != HU && next_random() % 2 == 0)
					soft[i] = -soft[i];
			{
				ubit_t interleaved[4 * BURST_DATA_BITS];
				unsigned int b;

				/* Restore the marker half, so only the comfort noise is damaged. */
				gsm0503_tch_hr_interleave(c, interleaved);
				for (b = 0; b < 4; b++) {
					ubit_t burst[BURST_BITS];
					unsigned int bit;

					memset(burst, FILL, sizeof(burst));
					gsm0503_tch_burst_map(&interleaved[b * BURST_DATA_BITS], burst, NULL, b >> 1);
					for (bit = 0; bit < BURST_BITS; bit++)
						if (burst[bit] != FILL)
							soft[b * BURST_BITS + bit] = burst[bit] ? -127 : 127;
				}
			}
			snprintf(name, sizeof(name), "sid_update_bad_%u", pair);
			decode_record(name, soft, 0, phase, acs_mixed, 4, 1, AMR_OTHER, NULL);
		}

	for (id = 0; id < 4; id++)
		for (phase = 0; phase < 2; phase++) {
			/* SID_FIRST_P1 on bursts 0 to 3, SID_FIRST_P2 on the even bits of 2 and 3. */
			memset(stream, FILL, sizeof(stream));
			marked_block(c, id, marker_0, marker_0);
			map_tch(stream, c, 0, 3, 0);
			repeated_block(c, id, 0);
			map_tch(&stream[2 * BURST_BITS], c, 0, 1, 0);
			soften(soft, stream, sizeof(stream), 127);
			dtx_source(AHS_SID_FIRST_P1, id, -1, NULL);
			snprintf(name, sizeof(name), "sid_first_p1_%u", id);
			decode_record(name, soft, 0, phase, acs_mixed, 4, (id + 1) % 4, AMR_OTHER, NULL);
			dtx_source(AHS_SID_FIRST_P2, id, -1, NULL);
			snprintf(name, sizeof(name), "sid_first_p2_%u", id);
			decode_record(name, &soft[2 * BURST_BITS], 1, phase, acs_mixed, 4, (id + 1) % 4,
				      AHS_SID_FIRST_P1, NULL);

			/* ONSET on the odd bits of bursts 2 and 3, before speech from burst 2. */
			memset(stream, FILL, sizeof(stream));
			repeated_block(c, id, 1);
			map_tch(stream, c, 2, 3, 0);
			speech_after(stream);
			soften(soft, stream, sizeof(stream), 127);
			dtx_source(AHS_ONSET, id, -1, NULL);
			snprintf(name, sizeof(name), "onset_%u", id);
			decode_record(name, soft, 0, phase, acs_mixed, 4, (id + 1) % 4, AMR_OTHER, NULL);
			decode_record(name, soft, 0, phase, acs_mixed, 4, (id + 1) % 4, NO_DTX, NULL);
			snprintf(name, sizeof(name), "onset_speech_%u", id);
			decode_record(name, &soft[2 * BURST_BITS], 1, 0, acs_mixed, 4, SENTINEL, AHS_ONSET, NULL);

			/*
			 * SID_FIRST_INH: the first two bursts of a SID_FIRST_P1, then the INH on
			 * the odd bits of bursts 2 and 3, with speech from burst 2.
			 */
			memset(stream, FILL, sizeof(stream));
			marked_block(c, id, marker_0, marker_1);
			map_tch(stream, c, 0, 3, 0);
			speech_after(stream);
			soften(soft, stream, sizeof(stream), 127);
			dtx_source(AHS_SID_FIRST_INH, id, -1, NULL);
			snprintf(name, sizeof(name), "sid_first_inh_%u", id);
			decode_record(name, soft, 0, phase, acs_mixed, 4, (id + 1) % 4, AMR_OTHER, NULL);

			/*
			 * SID_UPDATE_INH: the first two bursts of a SID_UPDATE, all of their bits,
			 * then the INH on the odd bits of bursts 2 and 3, with speech from burst 2.
			 */
			for (i = 0; i < 35; i++)
				comfort_noise[i] = next_random() & 1;
			memset(stream, FILL, sizeof(stream));
			sid_update_coded(c, (id + 2) % 4, id, comfort_noise);
			map_tch(stream, c + BLOCK_LEN, 2, 3, 1);
			marked_block(c, id, marker_1, marker_0);
			map_tch(stream, c, 0, 3, 0);
			speech_after(stream);
			soften(soft, stream, sizeof(stream), 127);
			dtx_source(AHS_SID_UPDATE_INH, id, -1, NULL);
			snprintf(name, sizeof(name), "sid_update_inh_%u", id);
			decode_record(name, soft, 0, phase, acs_mixed, 4, (id + 1) % 4, AMR_OTHER, NULL);
		}

	/* The same DTX blocks with a codec set smaller than the in-band data. */
	memset(stream, FILL, sizeof(stream));
	marked_block(c, 3, marker_0, marker_0);
	map_tch(stream, c, 0, 3, 0);
	repeated_block(c, 3, 0);
	map_tch(&stream[2 * BURST_BITS], c, 0, 1, 0);
	soften(soft, stream, sizeof(stream), 127);
	dtx_source(AHS_SID_FIRST_P2, 3, -1, NULL);
	decode_record("sid_first_p2_small_acs", &soft[2 * BURST_BITS], 1, 0, acs_mixed, 2, 0, AHS_SID_FIRST_P1,
		      NULL);
	memset(stream, FILL, sizeof(stream));
	repeated_block(c, 3, 1);
	map_tch(stream, c, 2, 3, 0);
	soften(soft, stream, sizeof(stream), 127);
	dtx_source(AHS_ONSET, 3, -1, NULL);
	decode_record("onset_small_acs", soft, 0, 0, acs_mixed, 2, 0, AMR_OTHER, NULL);
	for (i = 0; i < 35; i++)
		comfort_noise[i] = next_random() & 1;
	memset(stream, FILL, sizeof(stream));
	sid_update_coded(c, 1, 3, comfort_noise);
	map_tch(stream, c, 0, 3, 0);
	map_tch(stream, c + BLOCK_LEN, 0, 3, 1);
	soften(soft, stream, sizeof(stream), 127);
	dtx_source(AHS_SID_UPDATE, 3, 1, comfort_noise);
	decode_record("sid_update_small_acs", soft, 0, 0, acs_mixed, 2, 0, AMR_OTHER, NULL);
}

static void decode_cases(void)
{
	static const uint8_t full_codec[4] = { 4, 5, 6, 7 };
	static const uint8_t bad_codec[4] = { 8, 9, 10, 255 };
	uint8_t data[64];
	ubit_t bursts[BURSTS_LEN];
	sbit_t soft[BURSTS_LEN];
	char name[24], source[32];
	unsigned int mode, i, position, run;

	for (mode = 0; mode < AHS_MODES; mode++) {
		random_bytes(data, sizeof(data));
		snprintf(name, sizeof(name), "speech_%u", mode);
		decode_speech(name, data, mode_bytes[mode], acs_for(mode), ft_for(mode));
		snprintf(name, sizeof(name), "bfi_%u", mode);
		snprintf(source, sizeof(source), "%s_source", name);
		encode_record(source, data, 0, 0, acs_for(mode), 4, ft_for(mode), 0, bursts);
		soften(soft, bursts, BURSTS_LEN, 127);
		decode_record(name, soft, 0, 0, acs_for(mode), 4, SENTINEL, NO_DTX, NULL);
	}
	for (i = 0; i < 4; i++) {
		random_bytes(data, sizeof(data));
		snprintf(name, sizeof(name), "mixed_%u", i);
		snprintf(source, sizeof(source), "%s_source", name);
		encode_record(source, data, mode_bytes[acs_mixed[i]], 0, acs_mixed, 4, i, 0, bursts);
		soften(soft, bursts, BURSTS_LEN, 127);
		decode_record(name, soft, 0, 0, acs_mixed, 4, SENTINEL, NO_DTX, NULL);
		/* A CMR: the in-band data is i, the frame type 3 - i. */
		snprintf(name, sizeof(name), "cmr_%u", i);
		snprintf(source, sizeof(source), "%s_source", name);
		encode_record(source, data, mode_bytes[acs_mixed[3 - i]], 1, acs_mixed, 4, 3 - i, i, bursts);
		soften(soft, bursts, BURSTS_LEN, 127);
		decode_record(name, soft, 0, 1, acs_mixed, 4, 3 - i, NO_DTX, NULL);
		decode_record(name, soft, 0, 0, acs_mixed, 4, SENTINEL, NO_DTX, NULL);
	}

	/* In-band data beyond a codec set of two returns the in-band data. */
	random_bytes(data, sizeof(data));
	for (i = 0; i < 4; i++) {
		snprintf(name, sizeof(name), "small_acs_%u", i);
		snprintf(source, sizeof(source), "%s_source", name);
		encode_record(source, data, mode_bytes[0], 1, acs_low, 4, 0, i, bursts);
		soften(soft, bursts, BURSTS_LEN, 127);
		decode_record(name, soft, 0, 0, acs_low, 2, SENTINEL, NO_DTX, NULL);
		decode_record(name, soft, 0, 1, acs_low, 2, 0, NO_DTX, NULL);
		decode_record(name, soft, 0, 0, acs_low, 2, SENTINEL, AMR_OTHER, NULL);
	}
	/* Modes TCH/AHS doesn't have, and codec numbers that aren't AMR modes. */
	for (i = 0; i < 4; i++) {
		snprintf(name, sizeof(name), "full_rate_mode_%u", i);
		snprintf(source, sizeof(source), "%s_source", name);
		encode_record(source, data, mode_bytes[0], 1, acs_low, 4, 0, i, bursts);
		soften(soft, bursts, BURSTS_LEN, 127);
		decode_record(name, soft, 0, 0, full_codec, 4, SENTINEL, NO_DTX, NULL);
		decode_record(name, soft, 0, 1, full_codec, 4, 3, NO_DTX, NULL);
	}
	decode_record("unknown_codec", soft, 0, 0, bad_codec, 4, SENTINEL, NO_DTX, NULL);
	decode_record("unknown_codec", soft, 0, 1, bad_codec, 4, 0, NO_DTX, NULL);

	for (i = 0; i < 2; i++) {
		random_bytes(data, sizeof(data));
		decode_facch(i ? "facch_random" : "facch", data);
	}
	/* Speech decoded with a DTX state: the flags are clear, so it is speech. */
	random_bytes(data, sizeof(data));
	encode_record("speech_after_sid_source", data, mode_bytes[2], 0, acs_low, 4, 2, 0, bursts);
	soften(soft, bursts, BURSTS_LEN, 127);
	decode_record("speech_after_sid_update", soft, 0, 0, acs_low, 4, SENTINEL, AHS_SID_UPDATE_CN, NULL);
	decode_record("speech_after_sid_first", soft, 0, 0, acs_low, 4, SENTINEL, AHS_SID_FIRST_P2, NULL);

	memset(soft, 0, sizeof(soft));
	decode_record("all_zero", soft, 0, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	decode_record("all_zero", soft, 0, 0, acs_low, 4, SENTINEL, AMR_OTHER, NULL);
	memset(soft, -127, sizeof(soft));
	decode_record("all_negative", soft, 0, 0, acs_low, 4, SENTINEL, NO_DTX, NULL);
	decode_record("all_negative", soft, 0, 0, acs_low, 4, SENTINEL, AMR_OTHER, NULL);
	for (run = 0; run < 8; run++) {
		for (position = 0; position < BURSTS_LEN; position++)
			soft[position] = (int)(next_random() % 255) - 127;
		decode_record("random_soft", soft, run >> 2 & 1, run & 1, acs_mixed, 4, run % 4,
			      run < 4 ? NO_DTX : AMR_OTHER, NULL);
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

/* The next result line of upstream's .ok output, or a failure. */
static void expect_line(FILE *ok, char *line, size_t max)
{
	do {
		if (!fgets(line, max, ok))
			fail_upstream("output ended early");
		line[strcspn(line, "\n")] = '\0';
	} while (strncmp(line, " ==>", 4) && strncmp(line, " ====>", 6));
}

/* Replays upstream's TCH/AHS cases in tests/dtx/dtx_gsm0503_test.c. */
static void replay_upstream(const char *source_path, const char *ok_path)
{
	static const char *const samples[] = {
		"char sample_ahs_sid_update_frame[]", "char sample_ahs_sid_first_p1_frame[]",
		"char sample_ahs_sid_first_p2_frame[]", "char sample_ahs_onset_frame[]",
		"char sample_sid_first_inh_frame[]",	"char sample_sid_update_inh_frame[]",
	};
	FILE *source = fopen(source_path, "r"), *ok = fopen(ok_path, "r");
	char text[4096], line[1024], expected[1024];
	sbit_t coded[DETECT_LEN], bursts[STREAM_BURSTS * BURST_BITS];
	/* Upstream's DTX state is left over from its TCH/AFS calls; TCH/AHS doesn't read it. */
	uint8_t codec[4] = { 0, 1, 2, 3 }, data[MAX_FRAME + GUARD], dtx = AFS_SID_UPDATE_CN, ft = 0, cmr = 0;
	unsigned int i, j;
	int n_errors, n_bits_total, mode_id, rc;

	if (!source || !ok) {
		perror(source ? ok_path : source_path);
		exit(EXIT_FAILURE);
	}

	/* The three AFS detection lines are for the AFS harness. */
	for (i = 0; i < 3; i++)
		expect_line(ok, line, sizeof(line));
	for (i = 0; i < ARRAY_SIZE(samples); i++) {
		enum gsm0503_amr_dtx_frames frame;

		if (upstream_string(source, samples[i], text, sizeof(text)) < DETECT_LEN)
			fail_upstream("sample length");
		for (j = 0; j < DETECT_LEN; j++)
			coded[j] = text[j] == '1' ? -127 : 127;
		mode_id = -1;
		frame = gsm0503_detect_ahs_dtx_frame2(&n_errors, &n_bits_total, &mode_id, coded);
		printf("{\"kind\":\"detect\",\"case\":\"upstream\",\"in_band\":-1");
		hex("input", coded, DETECT_LEN);
		printf(",\"frame\":%u,\"n_errors\":%d,\"n_bits_total\":%d,\"mode_id\":%d}\n", frame, n_errors,
		       n_bits_total, mode_id);
		snprintf(expected, sizeof(expected), " ==> %s, n_errors=%d, n_bits_total=%d, mode_id=%d",
			 gsm0503_amr_dtx_frame_name(frame), n_errors, n_bits_total, mode_id);
		expect_line(ok, line, sizeof(line));
		if (strcmp(line, expected))
			fail_upstream("AHS DTX detection");
	}
	/* The AFS SID_UPDATE windows, two lines and one with data. */
	for (i = 0; i < 3; i++)
		expect_line(ok, line, sizeof(line));

	upstream_string(source, "const char *ahs_sid_update", text, sizeof(text));
	memset(bursts, 0, sizeof(bursts));
	if (osmo_hexparse(text, (uint8_t *)&bursts[2 * BURST_BITS], 10 * BURST_BITS) != 4 * BURST_BITS)
		fail_upstream("AHS SID_UPDATE sample");
	for (i = 0; i < 3; i++) {
		uint8_t dtx_in = dtx;

		/* Upstream starts each call with both at 0. */
		ft = 0;
		cmr = 0;
		memset(data, FILL, sizeof(data));
		clear_stack();
		rc = gsm0503_tch_ahs_decode_dtx(data, &bursts[2 * BURST_BITS * i], 0, 0, codec, 4, &ft, &cmr,
						&n_errors, &n_bits_total, &dtx);
		printf("{\"kind\":\"decode\",\"case\":\"upstream\",\"odd\":0,\"codec_mode_req\":0");
		hex("codec", codec, 4);
		printf(",\"ft_in\":%u,\"cmr_in\":%u,\"dtx_in\":%u", 0, 0, dtx_in);
		hex("input", &bursts[2 * BURST_BITS * i], BURSTS_LEN);
		printf(",\"rc\":%d,\"ft\":%u,\"cmr\":%u,\"dtx\":%u,\"n_errors\":%d,\"n_bits_total\":%d", rc, ft, cmr,
		       dtx, n_errors, n_bits_total);
		hex("data", data, sizeof(data));
		printf("}\n");
		snprintf(expected, sizeof(expected), " ==> gsm0503_tch_ahs_decode_dtx() yields '%s' (rc=%d, BER %d/%d)",
			 gsm0503_amr_dtx_frame_name(dtx), rc, n_errors, n_bits_total);
		expect_line(ok, line, sizeof(line));
		if (strcmp(line, expected))
			fail_upstream("AHS SID_UPDATE decode");
		if (rc > 0) {
			snprintf(expected, sizeof(expected), " ====> tch_data[] = { %s }", osmo_hexdump_nospc(data, rc));
			expect_line(ok, line, sizeof(line));
			if (strcmp(line, expected))
				fail_upstream("AHS SID_UPDATE data");
		}
	}

	/* The FACCH/F tagging line is for the AFS harness. */
	expect_line(ok, line, sizeof(line));
	/* FACCH/H tagging: every stealing flag of eight bursts set on otherwise unknown bursts. */
	memset(bursts, 0, sizeof(bursts));
	for (i = 0; i < 8; i++)
		bursts[i * BURST_BITS + (i >> 2 ? HL : HU)] = -127;
	decode_record("upstream_facch", bursts, 0, 0, codec, 4, 0, AHS_SID_UPDATE, NULL);
	dtx = AHS_SID_UPDATE;
	ft = 0;
	cmr = 0;
	clear_stack();
	rc = gsm0503_tch_ahs_decode_dtx(data, bursts, 0, 0, codec, 4, &ft, &cmr, &n_errors, &n_bits_total, &dtx);
	snprintf(expected, sizeof(expected), " ==> gsm0503_tch_ahs_decode_dtx() yields '%s' (rc=%d, BER %d/%d)",
		 gsm0503_amr_dtx_frame_name(dtx), rc, n_errors, n_bits_total);
	expect_line(ok, line, sizeof(line));
	if (strcmp(line, expected) || dtx != AMR_OTHER)
		fail_upstream("FACCH/H tagging");
	fclose(source);
	fclose(ok);
}

/*
 * Shows that gsm0503_tch_ahs_decode_dtx() reads memory it never wrote. A window holds the
 * first 228 bits of upstream's SID_FIRST_INH sample, all that a TCH/AHS block has. The
 * stack is first cleared, then filled with the rest of the sample's marker at each of the
 * 18 alignments it can take. The result changes with that memory. Not part of the fixture:
 * which alignment matches depends on how the library was compiled.
 */
static void uninitialized_evidence(const char *source_path)
{
	FILE *source = fopen(source_path, "r");
	char text[4096];
	ubit_t c[BLOCK_LEN], interleaved[4 * BURST_DATA_BITS], bursts[BURSTS_LEN];
	sbit_t soft[BURSTS_LEN];
	uint8_t pattern[18], codec[4] = { 0, 1, 2, 3 }, data[MAX_FRAME], dtx, ft, cmr;
	unsigned int i, phase;
	int n_errors, n_bits_total, rc;

	if (!source) {
		perror(source_path);
		exit(EXIT_FAILURE);
	}
	if (upstream_string(source, "char sample_sid_first_inh_frame[]", text, sizeof(text)) < DETECT_LEN)
		fail_upstream("sample length");
	fclose(source);
	for (i = 0; i < BLOCK_LEN; i++)
		c[i] = text[i] == '1';
	memset(bursts, FILL, sizeof(bursts));
	gsm0503_tch_hr_interleave(c, interleaved);
	for (i = 0; i < 4; i++)
		gsm0503_tch_burst_map(&interleaved[i * BURST_DATA_BITS], &bursts[i * BURST_BITS], NULL, i >> 1);
	for (i = 0; i < BURSTS_LEN; i++)
		soft[i] = bursts[i] == FILL ? 0 : bursts[i] ? -127 : 127;
	/* Odd bytes carry the marker, as the sample does from bit 229 on; even bytes are 0. */
	for (i = 0; i < 18; i++)
		pattern[i] = i % 2 ? (marker_1[i / 2] ? -127 : 127) : 0;

	for (phase = 0; phase <= 18; phase++) {
		dtx = AMR_OTHER;
		ft = 0;
		cmr = 0;
		if (phase == 18)
			clear_stack();
		else
			scrub_stack(pattern, sizeof(pattern), phase);
		rc = gsm0503_tch_ahs_decode_dtx(data, soft, 0, 0, codec, 4, &ft, &cmr, &n_errors, &n_bits_total, &dtx);
		printf("%s %2u: %s (rc=%d, BER %d/%d)\n", phase == 18 ? "cleared " : "pattern", phase,
		       gsm0503_amr_dtx_frame_name(dtx), rc, n_errors, n_bits_total);
	}
}

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "--uninitialized")) {
		uninitialized_evidence(argv[2]);
		return EXIT_SUCCESS;
	}
	if (argc != 3) {
		fprintf(stderr, "usage: %s dtx_gsm0503_test.c dtx_gsm0503_test.ok\n"
				"       %s --uninitialized dtx_gsm0503_test.c\n",
			argv[0], argv[0]);
		return EXIT_FAILURE;
	}
#ifdef TCH_AHS_BACKEND
	osmo_conv_init();
	FORCE(TCH_AHS_BACKEND);
#endif
	seed = 0x05032f06;

	printf("{\"schema\":\"gsm0503-tch-ahs-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	tables();
	replay_upstream(argv[1], argv[2]);
	encode_cases();
	decode_cases();
	detect_cases();
	detect_speech_cases();
	decode_dtx_cases();
	return EXIT_SUCCESS;
}
