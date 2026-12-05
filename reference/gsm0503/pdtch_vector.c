/*
 * Reference harness for libosmocoding's GSM 05.03 PDTCH CS-1 to CS-4 coding.
 *
 * Calls the public API directly and writes NDJSON: a metadata line, then one
 * record per table or call. The first argument is upstream's coding_test.ok; its
 * GPRS test_pdtch blocks are replayed and the run fails if a result differs from
 * the file.
 *
 * Building with -DPDTCH_BACKEND=gen, sse or sse_avx replaces the library's decoder
 * with the unchanged pinned source, forced to that backend. The runner uses this
 * only to compare backends. Fixtures come from the linked library.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <osmocom/coding/gsm0503_coding.h>
#include <osmocom/coding/gsm0503_tables.h>
#include <osmocom/core/bits.h>
#include <osmocom/core/conv.h>
#include <osmocom/core/utils.h>

#ifdef PDTCH_BACKEND
#include "conv_acc.c"
#define FORCE_(simd) INIT_POINTERS(simd)
#define FORCE(simd) FORCE_(simd)
#endif

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define BURST_BITS 116
#define BURSTS 4
#define BURSTS_LEN (BURSTS * BURST_BITS)
#define MAX_BLOCK 54
#define GUARD 4
#define FILL 0xa5
#define UPSTREAM_FILL 0x23
#define USF_UNSET 0xff
#define MAX_UPSTREAM 16
#define SEEDS 2
/* The stealing flags of burst B: hl(B), then hn(B). */
#define HL(burst) ((burst) * BURST_BITS + 57)
#define HN(burst) ((burst) * BURST_BITS + 58)

static const int lengths[] = { 23, 34, 40, 54 };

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

/* Prints a table of bytes, as signed values when the table holds soft bits. */
static void table_record(const char *name, const void *values, size_t count, int is_signed)
{
	size_t i;

	printf("{\"kind\":\"table\",\"name\":\"%s\",\"values\":\"", name);
	for (i = 0; i < count; i++) {
		if (is_signed)
			printf("%s%d", i ? " " : "", ((const int8_t *)values)[i]);
		else
			printf("%s%u", i ? " " : "", ((const uint8_t *)values)[i]);
	}
	printf("\"}\n");
}

static void tables(void)
{
	table_record("gsm0503_pdtch_hl_hn_ubit", gsm0503_pdtch_hl_hn_ubit, 4 * 8, 0);
	table_record("gsm0503_pdtch_hl_hn_sbit", gsm0503_pdtch_hl_hn_sbit, 4 * 8, 1);
	table_record("gsm0503_usf2six", gsm0503_usf2six, 8 * 6, 0);
	table_record("gsm0503_usf2twelve_ubit", gsm0503_usf2twelve_ubit, 8 * 12, 0);
	table_record("gsm0503_usf2twelve_sbit", gsm0503_usf2twelve_sbit, 8 * 12, 1);
	table_record("gsm0503_puncture_cs2", gsm0503_puncture_cs2, 588, 0);
	table_record("gsm0503_puncture_cs3", gsm0503_puncture_cs3, 676, 0);
}

/* Encodes into bursts that start as FILL and records the call. */
static int encode_record(const char *name, const uint8_t *data, int len, ubit_t *bursts)
{
	ubit_t recorded[BURSTS_LEN + GUARD];
	int rc;

	memset(recorded, FILL, sizeof(recorded));
	rc = gsm0503_pdtch_encode(recorded, data, len);
	printf("{\"kind\":\"encode\",\"case\":\"%s\",\"len\":%d", name, len);
	hex("data", data, len);
	printf(",\"rc\":%d", rc);
	hex("bursts", recorded, sizeof(recorded));
	printf("}\n");
	if (bursts)
		memcpy(bursts, recorded, BURSTS_LEN);
	return rc;
}

/* Decodes into a destination that starts as FILL, with every output pointer set. */
static void decode_record(const char *name, const sbit_t *soft)
{
	uint8_t data[MAX_BLOCK + GUARD], usf = USF_UNSET;
	int n_errors = -1, n_bits_total = -1, rc;

	memset(data, FILL, sizeof(data));
	rc = gsm0503_pdtch_decode(data, soft, &usf, &n_errors, &n_bits_total);
	printf("{\"kind\":\"decode\",\"case\":\"%s\"", name);
	hex("input", soft, BURSTS_LEN);
	printf(",\"rc\":%d,\"usf\":%u,\"n_errors\":%d,\"n_bits_total\":%d", rc, usf, n_errors, n_bits_total);
	hex("data", data, sizeof(data));
	printf("}\n");
}

static void soften(sbit_t *soft, const ubit_t *bursts, int level)
{
	unsigned int i;

	for (i = 0; i < BURSTS_LEN; i++)
		soft[i] = bursts[i] ? -level : level;
}

static int parse_hex(const char *text, uint8_t *data, size_t max)
{
	int len = osmo_hexparse(text, data, max);

	if (len < 0) {
		fprintf(stderr, "bad upstream data: %s\n", text);
		exit(EXIT_FAILURE);
	}
	return len;
}

static void fail_upstream(const char *what, size_t index)
{
	fprintf(stderr, "differs from upstream output: %s %zu\n", what, index);
	exit(EXIT_FAILURE);
}

/*
 * Reads the burst rows printed by coding_test.c's dump_ubits() and returns how many
 * there were. The line after the last row is consumed; it is never one of interest.
 */
static unsigned int parse_rows(FILE *file, ubit_t *bursts)
{
	char line[8192];
	unsigned int row, bit;

	for (row = 0; row < 8; row++) {
		char head[58], tail[58];
		unsigned int hl, hn;

		if (!fgets(line, sizeof(line), file) ||
		    sscanf(line, "%57s %x %x %57s", head, &hl, &hn, tail) != 4 || strlen(head) != 57 ||
		    strlen(tail) != 57)
			break;
		if (row >= BURSTS)
			continue;
		for (bit = 0; bit < 57; bit++) {
			bursts[row * BURST_BITS + bit] = head[bit] == 'E' ? UPSTREAM_FILL : head[bit] - '0';
			bursts[row * BURST_BITS + 59 + bit] = tail[bit] == 'E' ? UPSTREAM_FILL : tail[bit] - '0';
		}
		bursts[row * BURST_BITS + 57] = hl;
		bursts[row * BURST_BITS + 58] = hn;
	}
	return row;
}

struct upstream {
	uint8_t data[MAX_BLOCK];
	int len;
};

/*
 * Replays a GPRS test_pdtch() block and checks every printed value. Upstream dumps
 * only the first three bursts; the fourth is checked through the decode.
 */
static void replay_pdtch(const struct upstream *block, const ubit_t *expected_bits, const uint8_t *expected,
			 int n_errors, int n_bits_total, size_t index)
{
	ubit_t bursts[BURSTS_LEN];
	sbit_t soft[BURSTS_LEN];
	uint8_t decoded[MAX_BLOCK];
	int rc, actual_errors, actual_total;

	memset(bursts, UPSTREAM_FILL, sizeof(bursts));
	if (gsm0503_pdtch_encode(bursts, block->data, block->len) != BURSTS_LEN ||
	    memcmp(bursts, expected_bits, 3 * BURST_BITS))
		fail_upstream("test_pdtch bursts", index);
	encode_record("upstream", block->data, block->len, NULL);

	osmo_ubit2sbit(soft, bursts, BURSTS_LEN);
	decode_record("upstream", soft);
	/* Like upstream, clear the uncoded tail bits of the destination first. */
	memset(decoded, 0, sizeof(decoded));
	rc = gsm0503_pdtch_decode(decoded, soft, NULL, &actual_errors, &actual_total);
	if (rc != block->len || actual_errors != n_errors || actual_total != n_bits_total ||
	    memcmp(decoded, expected, block->len) || memcmp(decoded, block->data, block->len))
		fail_upstream("test_pdtch decode", index);
}

static void upstream_blocks(const char *path, struct upstream *blocks, size_t *count)
{
	char line[8192];
	FILE *file = fopen(path, "r");
	struct upstream block = { .len = -1 };
	ubit_t expected_bits[BURSTS_LEN];
	uint8_t expected[MAX_BLOCK];
	int have_bits = 0;

	if (!file) {
		perror(path);
		exit(EXIT_FAILURE);
	}
	*count = 0;
	while (fgets(line, sizeof(line), file)) {
		int n_errors, n_bits_total;

		line[strcspn(line, "\n")] = '\0';
		if (!strncmp(line, "Encoding: ", 10)) {
			/* Other tests encode other lengths; only GPRS blocks reach pdtch_decode. */
			uint8_t any[256];

			block.len = parse_hex(line + 10, any, sizeof(any));
			if (block.len <= MAX_BLOCK)
				memcpy(block.data, any, block.len);
			have_bits = 0;
		} else if (!strcmp(line, "U-Bits:")) {
			have_bits = parse_rows(file, expected_bits) >= 3;
		} else if (!strncmp(line, "Decoded: ", 9) && block.len >= 0 && block.len <= MAX_BLOCK) {
			parse_hex(line + 9, expected, sizeof(expected));
		} else if (sscanf(line, "pdtch_decode: n_errors=%d n_bits_total=%d", &n_errors, &n_bits_total) ==
			   2) {
			if (!have_bits || *count == MAX_UPSTREAM)
				fail_upstream("test_pdtch layout", *count);
			replay_pdtch(&block, expected_bits, expected, n_errors, n_bits_total, *count);
			blocks[(*count)++] = block;
		}
	}
	fclose(file);
	if (*count != 8) {
		fprintf(stderr, "expected 8 GPRS test_pdtch blocks in %s\n", path);
		exit(EXIT_FAILURE);
	}
}

static void random_block(uint8_t *data, int len)
{
	int i;

	for (i = 0; i < len; i++)
		data[i] = next_random() & 0xff;
}

/* Sets the USF, the low three bits of the first octet. */
static void set_usf(uint8_t *data, unsigned int usf)
{
	data[0] = (data[0] & ~7) | (usf & 7);
}

static void encode_cases(void)
{
	static const int invalid[] = { 0, 1, 22, 24, 33, 35, 39, 41, 53, 55, 255 };
	uint8_t data[256];
	char name[32];
	unsigned int cs, bit, usf, run;
	size_t i;

	/* Every bit, including the spare bits of the last octet that aren't coded. */
	for (cs = 0; cs < 4; cs++)
		for (bit = 0; bit < 8 * (unsigned int)lengths[cs]; bit++) {
			memset(data, 0, sizeof(data));
			data[bit / 8] ^= 0x80 >> (bit % 8);
			snprintf(name, sizeof(name), "walking_bit_cs%u", cs + 1);
			encode_record(name, data, lengths[cs], NULL);
		}
	for (cs = 0; cs < 4; cs++) {
		snprintf(name, sizeof(name), "usf_cs%u", cs + 1);
		random_block(data, lengths[cs]);
		for (usf = 0; usf < 8; usf++) {
			set_usf(data, usf);
			encode_record(name, data, lengths[cs], NULL);
		}
		snprintf(name, sizeof(name), "random_cs%u", cs + 1);
		for (run = 0; run < 4; run++) {
			random_block(data, lengths[cs]);
			encode_record(name, data, lengths[cs], NULL);
		}
	}
	random_block(data, sizeof(data));
	for (i = 0; i < ARRAY_SIZE(invalid); i++)
		encode_record("invalid_length", data, invalid[i], NULL);
}

/* Decodes one block in many conditions. */
static void decode_block(const char *kind, const uint8_t *data, int len)
{
	static const int levels[] = { 127, 64, 8, 1 };
	static const unsigned int erased[][BURSTS] = {
		{ 1, 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 0, 0 }, { 1, 0, 1, 0 },
	};
	static const unsigned int flips[] = { 1, 4, 16, 32, 64, 96 };
	static const int noise[] = { 32, 96, 192 };
	ubit_t bursts[BURSTS_LEN];
	sbit_t soft[BURSTS_LEN], clean[BURSTS_LEN];
	char name[48];
	size_t i, j;
	unsigned int run, count, position, cs;

	snprintf(name, sizeof(name), "%s_source", kind);
	if (encode_record(name, data, len, bursts) != BURSTS_LEN) {
		fprintf(stderr, "encoding failed\n");
		exit(EXIT_FAILURE);
	}
	soften(clean, bursts, 127);

	for (i = 0; i < ARRAY_SIZE(levels); i++) {
		soften(soft, bursts, levels[i]);
		snprintf(name, sizeof(name), "%s_clean_%d", kind, levels[i]);
		decode_record(name, soft);
	}
	for (i = 0; i < ARRAY_SIZE(erased); i++) {
		memcpy(soft, clean, sizeof(soft));
		for (j = 0; j < BURSTS; j++)
			if (erased[i][j])
				memset(soft + j * BURST_BITS, 0, BURST_BITS);
		snprintf(name, sizeof(name), "%s_erased_bursts_%zu", kind, i);
		decode_record(name, soft);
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
			decode_record(name, soft);
		}
	for (i = 0; i < ARRAY_SIZE(noise); i++)
		for (run = 0; run < SEEDS; run++) {
			soften(soft, bursts, 64);
			for (position = 0; position < BURSTS_LEN; position++) {
				int value = soft[position] + (int)(next_random() % (2 * noise[i] + 1)) - noise[i];

				soft[position] = value > 127 ? 127 : value < -127 ? -127 : value;
			}
			snprintf(name, sizeof(name), "%s_noise_%d", kind, noise[i]);
			decode_record(name, soft);
		}
	for (run = 0; run < SEEDS; run++) {
		memcpy(soft, clean, sizeof(soft));
		for (count = 0; count < 150; count++)
			soft[next_random() % BURSTS_LEN] = 0;
		snprintf(name, sizeof(name), "%s_erasures_150", kind);
		decode_record(name, soft);
	}
	/* The stealing flags of each coding scheme, which pick the decoder. */
	for (cs = 0; cs < 4; cs++) {
		memcpy(soft, clean, sizeof(soft));
		for (j = 0; j < BURSTS; j++) {
			soft[HL(j)] = gsm0503_pdtch_hl_hn_sbit[cs][2 * j];
			soft[HN(j)] = gsm0503_pdtch_hl_hn_sbit[cs][2 * j + 1];
		}
		snprintf(name, sizeof(name), "%s_flags_cs%u", kind, cs + 1);
		decode_record(name, soft);
	}
	/* No flag information: every scheme is as close, and the first wins. */
	memcpy(soft, clean, sizeof(soft));
	for (j = 0; j < BURSTS; j++)
		soft[HL(j)] = soft[HN(j)] = 0;
	snprintf(name, sizeof(name), "%s_flags_zero", kind);
	decode_record(name, soft);
	/* One flag wrong. */
	memcpy(soft, clean, sizeof(soft));
	soft[HN(2)] = -soft[HN(2)];
	snprintf(name, sizeof(name), "%s_flags_one_wrong", kind);
	decode_record(name, soft);
}

static void decode_cases(const struct upstream *blocks, size_t count)
{
	uint8_t data[MAX_BLOCK];
	sbit_t soft[BURSTS_LEN];
	ubit_t bursts[BURSTS_LEN];
	char name[32];
	size_t i;
	unsigned int cs, usf, run, position;

	for (i = 0; i < count; i++) {
		snprintf(name, sizeof(name), "upstream_cs%d",
			 blocks[i].len == 23 ? 1 : blocks[i].len == 34 ? 2 : blocks[i].len == 40 ? 3 : 4);
		decode_block(name, blocks[i].data, blocks[i].len);
	}
	for (cs = 0; cs < 4; cs++) {
		random_block(data, lengths[cs]);
		snprintf(name, sizeof(name), "random_cs%u", cs + 1);
		decode_block(name, data, lengths[cs]);
		/* Each USF, clean, to show how it comes back. */
		snprintf(name, sizeof(name), "usf_cs%u", cs + 1);
		for (usf = 0; usf < 8; usf++) {
			set_usf(data, usf);
			snprintf(name, sizeof(name), "usf_cs%u_source", cs + 1);
			encode_record(name, data, lengths[cs], bursts);
			soften(soft, bursts, 127);
			snprintf(name, sizeof(name), "usf_cs%u", cs + 1);
			decode_record(name, soft);
		}
	}

	memset(soft, 0, sizeof(soft));
	decode_record("all_zero", soft);
	memset(soft, -127, sizeof(soft));
	decode_record("all_negative", soft);
	memset(soft, 127, sizeof(soft));
	decode_record("all_positive", soft);
	for (run = 0; run < 8; run++) {
		for (position = 0; position < BURSTS_LEN; position++)
			soft[position] = (int)(next_random() % 255) - 127;
		decode_record("random_soft", soft);
	}
}

int main(int argc, char **argv)
{
	struct upstream blocks[MAX_UPSTREAM];
	size_t count;

	if (argc != 2) {
		fprintf(stderr, "usage: %s coding_test.ok\n", argv[0]);
		return EXIT_FAILURE;
	}
#ifdef PDTCH_BACKEND
	osmo_conv_init();
	FORCE(PDTCH_BACKEND);
#endif
	seed = 0x05035c00;

	printf("{\"schema\":\"gsm0503-pdtch-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	tables();
	upstream_blocks(argv[1], blocks, &count);
	encode_cases();
	decode_cases(blocks, count);
	return EXIT_SUCCESS;
}
