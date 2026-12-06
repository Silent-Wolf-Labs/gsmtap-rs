/*
 * Reference harness for libosmocoding's GSM 05.03 circuit switched data channels:
 * TCH/F14.4, TCH/F9.6, TCH/F4.8, TCH/H4.8, TCH/F2.4 and TCH/H2.4, and the TCH/F9.6
 * interleaver they share.
 *
 * Calls the public API directly and writes NDJSON: a metadata line, then one record per
 * call or burst stream. The first argument is upstream's coding_test.ok; its test_csd
 * cases, with and without FACCH, are replayed and the run fails if a result differs
 * from the file.
 *
 * Data is unpacked bits, one byte per bit, as the C API takes it. Every encoder but
 * TCH/F2.4 adds its block into bursts the caller already holds, so encode records give
 * the bursts before and after the call. A stream record encodes consecutive blocks, a
 * new one every fourth burst, as a channel carries them, optionally with a FACCH
 * stealing bits; decode records take windows of such streams.
 *
 * Building with -DCSD_BACKEND=gen, sse or sse_avx replaces the library's decoder with
 * the unchanged pinned source, forced to that backend. The runner uses this only to
 * compare backends. Fixtures come from the linked library.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <osmocom/coding/gsm0503_coding.h>
#include <osmocom/coding/gsm0503_interleaving.h>
#include <osmocom/core/bits.h>
#include <osmocom/core/conv.h>
#include <osmocom/core/utils.h>
#include <osmocom/gsm/protocol/gsm_04_08.h>

#ifdef CSD_BACKEND
#include "conv_acc.c"
#define FORCE_(simd) INIT_POINTERS(simd)
#define FORCE(simd) FORCE_(simd)
#endif

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define BURST_BITS 116
#define BURST_DATA_BITS 114
#define CODED_LEN 456
#define WIDE_BURSTS 22
#define INTERLEAVED_LEN (WIDE_BURSTS * BURST_DATA_BITS)
#define MAX_BURSTS WIDE_BURSTS
#define MAX_WINDOW (MAX_BURSTS * BURST_BITS)
#define MAX_BITS 290
#define GUARD 4
#define FILL 0xa5
#define SEEDS 2
/* Blocks in a stream, and the block decoded from it, whose window the stream fills. */
#define STREAM_BLOCKS 11
#define STREAM_MIDDLE 5
#define STREAM_BURSTS (4 * (STREAM_BLOCKS - 1) + MAX_BURSTS)
#define STREAM_LEN (STREAM_BURSTS * BURST_BITS)
#define HL 57
#define HU 58

struct channel {
	const char *name;
	unsigned int bits;
	unsigned int bursts;
	int half_rate;
	int (*encode)(ubit_t *bursts, const ubit_t *data);
	int (*decode)(ubit_t *data, const sbit_t *bursts, int *n_errors, int *n_bits_total);
};

static const struct channel channels[] = {
	{ "tch_f144", 290, WIDE_BURSTS, 0, gsm0503_tch_fr144_encode, gsm0503_tch_fr144_decode },
	{ "tch_f96", 240, WIDE_BURSTS, 0, gsm0503_tch_fr96_encode, gsm0503_tch_fr96_decode },
	{ "tch_f48", 120, WIDE_BURSTS, 0, gsm0503_tch_fr48_encode, gsm0503_tch_fr48_decode },
	{ "tch_h48", 240, WIDE_BURSTS, 1, gsm0503_tch_hr48_encode, gsm0503_tch_hr48_decode },
	{ "tch_f24", 72, 8, 0, gsm0503_tch_fr24_encode, gsm0503_tch_fr24_decode },
	{ "tch_h24", 144, WIDE_BURSTS, 1, gsm0503_tch_hr24_encode, gsm0503_tch_hr24_decode },
};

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

static void fail(const char *what, const char *detail)
{
	fprintf(stderr, "%s: %s\n", what, detail);
	exit(EXIT_FAILURE);
}

static void random_bits(ubit_t *data, unsigned int bits)
{
	unsigned int i;

	for (i = 0; i < bits; i++)
		data[i] = next_random() & 1;
}

static void interleave_records(void)
{
	/* The low and high bytes of each position together give the whole permutation. */
	uint8_t coded[CODED_LEN], interleaved[INTERLEAVED_LEN];
	uint8_t coded_out[CODED_LEN + GUARD], interleaved_out[INTERLEAVED_LEN + GUARD];
	unsigned int pass, i;

	for (pass = 0; pass < 3; pass++) {
		const char *name = pass == 0 ? "position_low" : pass == 1 ? "position_high" : "random";

		for (i = 0; i < CODED_LEN; i++)
			coded[i] = pass == 0 ? i & 0xff : pass == 1 ? i >> 8 : next_random() & 0xff;
		memset(interleaved_out, FILL, sizeof(interleaved_out));
		gsm0503_tch_f96_interleave(coded, interleaved_out);
		printf("{\"kind\":\"interleave\",\"case\":\"%s\"", name);
		hex("in", coded, sizeof(coded));
		hex("out", interleaved_out, sizeof(interleaved_out));
		printf("}\n");

		for (i = 0; i < INTERLEAVED_LEN; i++)
			interleaved[i] = pass == 0 ? i & 0xff : pass == 1 ? i >> 8 : next_random() & 0xff;
		memset(coded_out, FILL, sizeof(coded_out));
		gsm0503_tch_f96_deinterleave((sbit_t *)coded_out, (const sbit_t *)interleaved);
		printf("{\"kind\":\"deinterleave\",\"case\":\"%s\"", name);
		hex("in", interleaved, sizeof(interleaved));
		hex("out", coded_out, sizeof(coded_out));
		printf("}\n");
	}
}

/* Encodes one bit set in an otherwise zero block into cleared bursts; records the ones. */
static void encode_bit_records(const struct channel *ch)
{
	ubit_t data[MAX_BITS], bursts[MAX_WINDOW + GUARD];
	unsigned int bit, i;
	int rc, first;

	for (bit = 0; bit < ch->bits; bit++) {
		memset(data, 0, sizeof(data));
		data[bit] = 1;
		memset(bursts, 0, sizeof(bursts));
		rc = ch->encode(bursts, data);
		printf("{\"kind\":\"encode_bit\",\"channel\":\"%s\",\"bit\":%u,\"rc\":%d,\"ones\":[", ch->name, bit,
		       rc);
		first = 1;
		for (i = 0; i < sizeof(bursts); i++)
			if (bursts[i]) {
				if (bursts[i] != 1)
					fail("encode_bit", "a cleared burst bit became neither 0 nor 1");
				printf("%s%u", first ? "" : ",", i);
				first = 0;
			}
		printf("]}\n");
	}
}

/* Encodes random data into bursts that start as `before`; records both. */
static void encode_record(const struct channel *ch, const char *name, const ubit_t *data, const ubit_t *before)
{
	ubit_t bursts[MAX_WINDOW + GUARD];
	size_t len = ch->bursts * BURST_BITS;
	int rc;

	memset(bursts, FILL, sizeof(bursts));
	memcpy(bursts, before, len);
	rc = ch->encode(bursts, data);
	printf("{\"kind\":\"encode\",\"channel\":\"%s\",\"case\":\"%s\"", ch->name, name);
	hex("data", data, ch->bits);
	hex("before", before, len);
	printf(",\"rc\":%d", rc);
	hex("bursts", bursts, len + GUARD);
	printf("}\n");
}

/* The same data into bursts holding other bits, and stealing flags that are set. */
static void encode_cases(const struct channel *ch)
{
	static const char *const prefills[] = {
		"zero", "fill", "ones", "hu_set", "hl_set", "flags_mixed", "random",
	};
	ubit_t data[MAX_BITS], before[MAX_WINDOW];
	size_t len = ch->bursts * BURST_BITS, i, b;
	unsigned int run;

	for (run = 0; run < 2; run++) {
		random_bits(data, ch->bits);
		for (i = 0; i < ARRAY_SIZE(prefills); i++) {
			for (b = 0; b < len; b++) {
				unsigned int bit = b % BURST_BITS, burst = b / BURST_BITS;
				int flag = bit == HL || bit == HU;

				switch (i) {
				case 0: before[b] = 0; break;
				case 1: before[b] = FILL; break;
				case 2: before[b] = !flag; break;
				case 3: before[b] = bit == HU; break;
				case 4: before[b] = bit == HL; break;
				/* Burst by burst: no flag, hu, hl, both; data bits 1. */
				case 5: before[b] = flag ? ((burst % 4) & (bit == HU ? 1 : 2)) != 0 : 1; break;
				default: before[b] = flag ? 0 : next_random() & 1; break;
				}
			}
			encode_record(ch, prefills[i], data, before);
		}
	}
}

/*
 * Encodes STREAM_BLOCKS blocks of `data`, block n at burst 4n, into cleared bursts.
 * With facch_block >= 0, a FACCH block of `l2` goes to burst 4 * facch_block, before
 * or after that data block is encoded.
 */
static void stream_encode(const struct channel *ch, ubit_t *stream, const ubit_t *data, int facch_block,
			  int facch_first, const uint8_t *l2)
{
	int n;

	memset(stream, 0, STREAM_LEN);
	for (n = 0; n < STREAM_BLOCKS; n++) {
		if (n == facch_block && facch_first)
			(ch->half_rate ? gsm0503_tch_hr_facch_encode : gsm0503_tch_fr_facch_encode)(
				&stream[4 * n * BURST_BITS], l2);
		if (ch->encode(&stream[4 * n * BURST_BITS], &data[n * ch->bits]) != 0)
			fail(ch->name, "stream encode");
		if (n == facch_block && !facch_first)
			(ch->half_rate ? gsm0503_tch_hr_facch_encode : gsm0503_tch_fr_facch_encode)(
				&stream[4 * n * BURST_BITS], l2);
	}
}

static void stream_record(const struct channel *ch, const char *name, const ubit_t *stream, const ubit_t *data,
			  int facch_block, int facch_first, const uint8_t *l2)
{
	printf("{\"kind\":\"stream\",\"channel\":\"%s\",\"case\":\"%s\",\"blocks\":%d,\"facch_block\":%d,"
	       "\"facch_first\":%d",
	       ch->name, name, STREAM_BLOCKS, facch_block, facch_first);
	hex("l2", l2, GSM_MACBLOCK_LEN);
	hex("data", data, STREAM_BLOCKS * ch->bits);
	hex("bursts", stream, STREAM_LEN);
	printf("}\n");
}

static void decode_record(const struct channel *ch, const char *name, const sbit_t *soft)
{
	ubit_t data[MAX_BITS + GUARD];
	int n_errors = -1, n_bits_total = -1, rc;

	memset(data, FILL, sizeof(data));
	rc = ch->decode(data, soft, &n_errors, &n_bits_total);
	printf("{\"kind\":\"decode\",\"channel\":\"%s\",\"case\":\"%s\"", ch->name, name);
	hex("input", soft, ch->bursts * BURST_BITS);
	printf(",\"rc\":%d,\"n_errors\":%d,\"n_bits_total\":%d", rc, n_errors, n_bits_total);
	hex("data", data, ch->bits + GUARD);
	printf("}\n");
}

static void facch_decode_record(const struct channel *ch, const char *name, const sbit_t *soft)
{
	uint8_t l2[GSM_MACBLOCK_LEN + GUARD];
	int n_errors = -1, n_bits_total = -1, rc;

	memset(l2, FILL, sizeof(l2));
	rc = (ch->half_rate ? gsm0503_tch_hr_facch_decode : gsm0503_tch_fr_facch_decode)(l2, soft, &n_errors,
											   &n_bits_total);
	printf("{\"kind\":\"facch_decode\",\"channel\":\"%s\",\"case\":\"%s\"", ch->name, name);
	hex("input", soft, (ch->half_rate ? 6 : 8) * BURST_BITS);
	printf(",\"rc\":%d,\"n_errors\":%d,\"n_bits_total\":%d", rc, n_errors, n_bits_total);
	hex("l2", l2, sizeof(l2));
	printf("}\n");
}

static void soften(sbit_t *soft, const ubit_t *bursts, size_t len, int level)
{
	size_t i;

	for (i = 0; i < len; i++)
		soft[i] = bursts[i] ? -level : level;
}

/* Decodes the middle block of a clean stream in many conditions. */
static void decode_cases(const struct channel *ch)
{
	static const int levels[] = { 127, 64, 8, 1 };
	static const unsigned int erased[][2] = { { 0, 1 }, { 10, 1 }, { 21, 1 }, { 4, 4 }, { 8, 6 } };
	static const unsigned int flips[] = { 1, 8, 24, 48, 64, 96, 128 };
	static const int noise[] = { 32, 96, 192 };
	ubit_t data[STREAM_BLOCKS * MAX_BITS], stream[STREAM_LEN];
	uint8_t l2[GSM_MACBLOCK_LEN];
	sbit_t soft_stream[STREAM_LEN], soft[MAX_WINDOW], clean[MAX_WINDOW];
	size_t len = ch->bursts * BURST_BITS, middle = 4 * STREAM_MIDDLE * BURST_BITS, i;
	unsigned int run, count, position;
	char name[48];
	int n;

	random_bits(data, STREAM_BLOCKS * ch->bits);
	memset(l2, GSM_MACBLOCK_PADDING, sizeof(l2));
	stream_encode(ch, stream, data, -1, 0, l2);
	stream_record(ch, "random", stream, data, -1, 0, l2);
	soften(clean, &stream[middle], len, 127);

	for (i = 0; i < ARRAY_SIZE(levels); i++) {
		snprintf(name, sizeof(name), "clean_%d", levels[i]);
		soften(soft, &stream[middle], len, levels[i]);
		decode_record(ch, name, soft);
	}
	for (i = 0; i < ARRAY_SIZE(erased); i++) {
		if (erased[i][0] + erased[i][1] > ch->bursts)
			continue;
		memcpy(soft, clean, len);
		memset(&soft[erased[i][0] * BURST_BITS], 0, erased[i][1] * BURST_BITS);
		snprintf(name, sizeof(name), "erased_bursts_%u_%u", erased[i][0], erased[i][1]);
		decode_record(ch, name, soft);
	}
	for (i = 0; i < ARRAY_SIZE(flips); i++)
		for (run = 0; run < SEEDS; run++) {
			uint8_t flipped[MAX_WINDOW] = { 0 };

			memcpy(soft, clean, len);
			for (count = 0; count < flips[i];) {
				position = next_random() % len;
				if (flipped[position])
					continue;
				flipped[position] = 1;
				soft[position] = -soft[position];
				count++;
			}
			snprintf(name, sizeof(name), "flips_%u", flips[i]);
			decode_record(ch, name, soft);
		}
	for (i = 0; i < ARRAY_SIZE(noise); i++)
		for (run = 0; run < SEEDS; run++) {
			soften(soft, &stream[middle], len, 64);
			for (position = 0; position < len; position++) {
				int value = soft[position] + (int)(next_random() % (2 * noise[i] + 1)) - noise[i];

				soft[position] = value > 127 ? 127 : value < -127 ? -127 : value;
			}
			snprintf(name, sizeof(name), "noise_%d", noise[i]);
			decode_record(ch, name, soft);
		}
	for (run = 0; run < SEEDS; run++) {
		memcpy(soft, clean, len);
		for (count = 0; count < len / 4; count++)
			soft[next_random() % len] = 0;
		decode_record(ch, "erasures_quarter", soft);
	}
	/* Stealing flags don't change a data decode. */
	memcpy(soft, clean, len);
	for (i = 0; i < ch->bursts; i++) {
		soft[i * BURST_BITS + HL] = -127;
		soft[i * BURST_BITS + HU] = -127;
	}
	decode_record(ch, "flags_set", soft);

	/* A FACCH steals bits around the middle block, written before or after it. */
	for (run = 0; run < 2; run++) {
		for (i = 0; i < sizeof(l2); i++)
			l2[i] = next_random() & 0xff;
		stream_encode(ch, stream, data, STREAM_MIDDLE, run, l2);
		stream_record(ch, run ? "facch_first" : "facch_after", stream, data, STREAM_MIDDLE, run, l2);
		soften(soft_stream, stream, STREAM_LEN, 127);
		facch_decode_record(ch, run ? "facch_first" : "facch_after", &soft_stream[middle]);
		for (n = STREAM_MIDDLE - 2; n <= STREAM_MIDDLE + 1; n++) {
			snprintf(name, sizeof(name), "%s_block_%+d", run ? "facch_first" : "facch_after",
				 n - STREAM_MIDDLE);
			decode_record(ch, name, &soft_stream[4 * n * BURST_BITS]);
		}
	}

	memset(soft, 0, len);
	decode_record(ch, "all_zero", soft);
	memset(soft, -127, len);
	decode_record(ch, "all_negative", soft);
	for (run = 0; run < 4; run++) {
		for (position = 0; position < len; position++)
			soft[position] = (int)(next_random() % 255) - 127;
		decode_record(ch, "random_soft", soft);
	}
}

/*
 * Upstream's test_csd() output, read from coding_test.ok: per FACCH run, channel and
 * block, the counts and the decoded bits, then the FACCH counts and block.
 */
struct expected_csd {
	int n_errors[3], n_bits_total[3];
	ubit_t bits[3][MAX_BITS];
	int facch_errors, facch_total;
	uint8_t facch[GSM_MACBLOCK_LEN];
	int blocks, have_facch;
};

static const char *upstream_name(const struct channel *ch)
{
	static const char *const names[] = { "TCH/F14.4", "TCH/F9.6", "TCH/F4.8",
					     "TCH/H4.8",  "TCH/F2.4", "TCH/H2.4" };

	return names[ch - channels];
}

static void read_upstream(const char *path, struct expected_csd expected[2][ARRAY_SIZE(channels)])
{
	char line[1024], name[32], kind;
	FILE *file = fopen(path, "r");
	int facch = -1, block, pattern, n_errors, n_bits_total;
	size_t c;

	if (!file) {
		perror(path);
		exit(EXIT_FAILURE);
	}
	memset(expected, 0, 2 * ARRAY_SIZE(channels) * sizeof(expected[0][0]));
	while (fgets(line, sizeof(line), file)) {
		struct expected_csd *e = NULL;

		if (!strncmp(line, "Testing CSD functions (no FACCH):", 33))
			facch = 0;
		else if (!strncmp(line, "Testing CSD functions (with FACCH):", 35))
			facch = 1;
		if (facch < 0 || strncmp(line, "test_csd(", 9))
			continue;
		if (sscanf(line, "test_csd(%31[^)]): block #%d (pattern 0x%x): n_errors=%d / n_bits_total=%d", name,
			   &block, &pattern, &n_errors, &n_bits_total) == 5) {
			unsigned int got = 0;

			for (c = 0; c < ARRAY_SIZE(channels); c++)
				if (!strcmp(name, upstream_name(&channels[c])))
					e = &expected[facch][c];
			if (!e || block != e->blocks || block > 2)
				fail("coding_test.ok", line);
			e->n_errors[block] = n_errors;
			e->n_bits_total[block] = n_bits_total;
			while (got < channels[c = e - expected[facch]].bits && fgets(line, sizeof(line), file)) {
				char *p;

				for (p = line; *p && *p != '\n'; p++)
					if (*p == '0' || *p == '1')
						e->bits[block][got++] = *p == '1';
			}
			if (got != channels[c].bits)
				fail("coding_test.ok", "short block");
			e->blocks++;
		} else if (sscanf(line, "test_csd(%31[^)]): FACCH/%c (pattern 0x2b): n_errors=%d / n_bits_total=%d",
				  name, &kind, &n_errors, &n_bits_total) == 4) {
			for (c = 0; c < ARRAY_SIZE(channels); c++)
				if (!strcmp(name, upstream_name(&channels[c])))
					e = &expected[facch][c];
			if (!e || !facch || !fgets(line, sizeof(line), file) ||
			    osmo_hexparse(line, e->facch, sizeof(e->facch)) != GSM_MACBLOCK_LEN)
				fail("coding_test.ok", "FACCH");
			e->facch_errors = n_errors;
			e->facch_total = n_bits_total;
			e->have_facch = 1;
		}
	}
	fclose(file);
	for (facch = 0; facch < 2; facch++)
		for (c = 0; c < ARRAY_SIZE(channels); c++)
			if (expected[facch][c].blocks != 3 || expected[facch][c].have_facch != facch)
				fail("coding_test.ok", "missing test_csd output");
}

/* Replays test_csd() as upstream runs it and checks every printed value. */
static void replay_upstream(const struct channel *ch, int facch, const struct expected_csd *e)
{
	static const uint8_t patterns[] = { 0x00, 0xaa, 0xff };
	ubit_t bursts_u[116 * (22 + 8)] = { 0 }, data[512];
	sbit_t bursts_s[116 * (22 + 8)] = { 0 };
	uint8_t l2[GSM_MACBLOCK_LEN];
	unsigned int i, j;
	int rc, n_errors, n_bits_total;
	char name[32];

	for (i = 0; i < ARRAY_SIZE(patterns); i++) {
		for (j = 0; j < ch->bits; j++)
			data[j] = (patterns[i] & (1 << (j % 8))) != 0;
		if (ch->encode(&bursts_u[i * 4 * 116], data) != 0)
			fail(ch->name, "upstream encode");
		if (facch && i == 1) {
			memset(l2, GSM_MACBLOCK_PADDING, sizeof(l2));
			rc = (ch->half_rate ? gsm0503_tch_hr_facch_encode : gsm0503_tch_fr_facch_encode)(
				&bursts_u[116 * 4], l2);
			if (rc != 0)
				fail(ch->name, "upstream FACCH encode");
		}
	}
	printf("{\"kind\":\"upstream_stream\",\"channel\":\"%s\",\"facch\":%d", ch->name, facch);
	hex("bursts", bursts_u, sizeof(bursts_u));
	printf("}\n");

	osmo_ubit2sbit(bursts_s, bursts_u, sizeof(bursts_s));
	for (i = 0; i < ARRAY_SIZE(patterns); i++) {
		snprintf(name, sizeof(name), "upstream%s_block_%u", facch ? "_facch" : "", i);
		decode_record(ch, name, &bursts_s[i * 4 * 116]);
		rc = ch->decode(data, &bursts_s[i * 4 * 116], &n_errors, &n_bits_total);
		if (rc != (int)ch->bits || n_errors != e->n_errors[i] || n_bits_total != e->n_bits_total[i] ||
		    memcmp(data, e->bits[i], ch->bits))
			fail(ch->name, "differs from upstream test_csd");
	}
	if (facch) {
		facch_decode_record(ch, "upstream_facch", &bursts_s[116 * 4]);
		rc = (ch->half_rate ? gsm0503_tch_hr_facch_decode : gsm0503_tch_fr_facch_decode)(
			l2, &bursts_s[116 * 4], &n_errors, &n_bits_total);
		if (rc != GSM_MACBLOCK_LEN || n_errors != e->facch_errors || n_bits_total != e->facch_total ||
		    memcmp(l2, e->facch, GSM_MACBLOCK_LEN))
			fail(ch->name, "differs from upstream test_csd FACCH");
	}
}

int main(int argc, char **argv)
{
	static struct expected_csd expected[2][ARRAY_SIZE(channels)];
	size_t c;
	int facch;

	if (argc != 2) {
		fprintf(stderr, "usage: %s coding_test.ok\n", argv[0]);
		return EXIT_FAILURE;
	}
#ifdef CSD_BACKEND
	osmo_conv_init();
	FORCE(CSD_BACKEND);
#endif
	seed = 0x05032f07;

	printf("{\"schema\":\"gsm0503-csd-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	interleave_records();
	read_upstream(argv[1], expected);
	for (facch = 0; facch < 2; facch++)
		for (c = 0; c < ARRAY_SIZE(channels); c++)
			replay_upstream(&channels[c], facch, &expected[facch][c]);
	for (c = 0; c < ARRAY_SIZE(channels); c++)
		encode_bit_records(&channels[c]);
	for (c = 0; c < ARRAY_SIZE(channels); c++)
		encode_cases(&channels[c]);
	for (c = 0; c < ARRAY_SIZE(channels); c++)
		decode_cases(&channels[c]);
	return EXIT_SUCCESS;
}
