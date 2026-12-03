/*
 * Reference harness for libosmocoding's GSM 05.03 RACH (8-bit and 11-bit) and SCH coding.
 *
 * Calls the public API directly and writes NDJSON: a metadata line, then one
 * record per call. The arguments are upstream's coding_test.ok and coding_test.c. The
 * harness replays test_rach, test_rach_ext and test_sch, decodes the six 11-bit bursts
 * that coding_test.c holds, and fails if a result differs from the upstream output.
 *
 * Building with -DRACH_SCH_BACKEND=gen, sse or sse_avx replaces the library's decoder
 * with the unchanged pinned source, forced to that backend. The runner uses this
 * only to compare backends. Fixtures come from the linked library.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <osmocom/coding/gsm0503_coding.h>
#include <osmocom/core/bits.h>
#include <osmocom/core/conv.h>
#include <osmocom/core/utils.h>

#ifdef RACH_SCH_BACKEND
#include "conv_acc.c"
#define FORCE_(simd) INIT_POINTERS(simd)
#define FORCE(simd) FORCE_(simd)
#endif

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define RACH_BITS 36
#define SCH_BITS 78
#define SCH_INFO_BYTES 4
#define GUARD 4
#define FILL 0xa5
#define SAMPLES 6
#define MAX_SCH 8
#define SEEDS 2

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

static void fail_upstream(const char *what, size_t index)
{
	fprintf(stderr, "differs from upstream output: %s %zu\n", what, index);
	exit(EXIT_FAILURE);
}

/* Encodes into a burst that starts as FILL and records the call. */
static void rach_encode_record(const char *name, uint16_t ra, uint8_t bsic, bool is_11bit, ubit_t *burst)
{
	ubit_t recorded[RACH_BITS + GUARD];
	int rc;

	memset(recorded, FILL, sizeof(recorded));
	rc = gsm0503_rach_ext_encode(recorded, ra, bsic, is_11bit);
	printf("{\"kind\":\"rach_encode\",\"case\":\"%s\",\"ra\":%u,\"bsic\":%u,\"is_11bit\":%d,\"rc\":%d", name, ra,
	       bsic, is_11bit, rc);
	hex("burst", recorded, sizeof(recorded));
	printf("}\n");
	if (burst)
		memcpy(burst, recorded, RACH_BITS);
}

/*
 * Decodes with gsm0503_rach_decode_ber() or gsm0503_rach_ext_decode_ber() and records
 * the call. The RA destination starts as FILL in every byte, and the counts as -1.
 * Returns the RA, or -1 when decoding failed.
 */
static int rach_decode_record(const char *name, const sbit_t *soft, uint8_t bsic, bool is_11bit)
{
	int n_errors = -1, n_bits_total = -1, rc;
	unsigned int ra;

	if (is_11bit) {
		uint16_t ra16;

		memset(&ra16, FILL, sizeof(ra16));
		rc = gsm0503_rach_ext_decode_ber(&ra16, soft, bsic, &n_errors, &n_bits_total);
		ra = ra16;
	} else {
		uint8_t ra8 = FILL;

		rc = gsm0503_rach_decode_ber(&ra8, soft, bsic, &n_errors, &n_bits_total);
		ra = ra8;
	}
	printf("{\"kind\":\"rach_decode\",\"case\":\"%s\",\"bsic\":%u,\"is_11bit\":%d", name, bsic, is_11bit);
	hex("input", soft, RACH_BITS);
	printf(",\"rc\":%d,\"ra\":%u,\"n_errors\":%d,\"n_bits_total\":%d}\n", rc, ra, n_errors, n_bits_total);
	return rc ? -1 : (int)ra;
}

static void sch_encode_record(const char *name, const uint8_t *info, ubit_t *burst)
{
	ubit_t recorded[SCH_BITS + GUARD];
	int rc;

	memset(recorded, FILL, sizeof(recorded));
	rc = gsm0503_sch_encode(recorded, info);
	printf("{\"kind\":\"sch_encode\",\"case\":\"%s\"", name);
	hex("info", info, SCH_INFO_BYTES);
	printf(",\"rc\":%d", rc);
	hex("burst", recorded, sizeof(recorded));
	printf("}\n");
	if (burst)
		memcpy(burst, recorded, SCH_BITS);
}

/* Decodes into a destination that starts as FILL and records the call. */
static int sch_decode_record(const char *name, const sbit_t *soft, uint8_t *decoded)
{
	uint8_t info[SCH_INFO_BYTES + GUARD];
	int rc;

	memset(info, FILL, sizeof(info));
	rc = gsm0503_sch_decode(info, soft);
	printf("{\"kind\":\"sch_decode\",\"case\":\"%s\"", name);
	hex("input", soft, SCH_BITS);
	printf(",\"rc\":%d", rc);
	hex("info", info, sizeof(info));
	printf("}\n");
	if (decoded)
		memcpy(decoded, info, SCH_INFO_BYTES);
	return rc;
}

static void soften(sbit_t *soft, const ubit_t *bits, size_t len, int level)
{
	size_t i;

	for (i = 0; i < len; i++)
		soft[i] = bits[i] ? -level : level;
}

/* Replays upstream's test_rach() and test_rach_ext(): every RA with three BSICs. */
static void replay_rach(void)
{
	static const uint8_t bsics[] = { 0x3f, 0x00, 0x1a };
	ubit_t burst[RACH_BITS];
	sbit_t soft[RACH_BITS];
	unsigned int format, ra, i;

	for (format = 0; format < 2; format++) {
		bool is_11bit = format == 1;

		for (ra = 0; ra < (is_11bit ? 2048u : 256u); ra++)
			for (i = 0; i < ARRAY_SIZE(bsics); i++) {
				rach_encode_record("upstream", ra, bsics[i], is_11bit, burst);
				osmo_ubit2sbit(soft, burst, RACH_BITS);
				memset(soft + (is_11bit ? 9 : 6), 0, 8);
				if (rach_decode_record("upstream", soft, bsics[i], is_11bit) != (int)ra)
					fail_upstream(is_11bit ? "test_rach_ext" : "test_rach", ra);
			}
	}
}

/* Reads the bursts of coding_test.c's test_rach_11bit table. */
static void upstream_samples(const char *path, sbit_t samples[SAMPLES][RACH_BITS])
{
	static const char start[] = "static const sbit_t test_rach_11bit[6][36] = {";
	char line[512];
	FILE *file = fopen(path, "r");
	int inside = 0, count = 0;

	if (!file) {
		perror(path);
		exit(EXIT_FAILURE);
	}
	while (fgets(line, sizeof(line), file)) {
		char *cursor = line, *end;

		if (!inside) {
			inside = !strncmp(line, start, strlen(start));
			continue;
		}
		if (!strncmp(line, "};", 2))
			break;
		while (*cursor) {
			long value;

			if (!strchr("-0123456789", *cursor)) {
				cursor++;
				continue;
			}
			value = strtol(cursor, &end, 10);
			if (value < -127 || value > 127 || count == SAMPLES * RACH_BITS)
				fail_upstream("test_rach_11bit table", count);
			samples[count / RACH_BITS][count % RACH_BITS] = value;
			count++;
			cursor = end;
		}
	}
	fclose(file);
	if (count != SAMPLES * RACH_BITS)
		fail_upstream("test_rach_11bit table", count);
}

static void replay_sch(const uint8_t *info, const char *bits, const uint8_t *expected, size_t index)
{
	ubit_t burst[SCH_BITS];
	sbit_t soft[SCH_BITS];
	uint8_t decoded[SCH_INFO_BYTES];
	unsigned int i;

	sch_encode_record("upstream", info, burst);
	for (i = 0; i < SCH_BITS; i++)
		if (burst[i] != bits[i] - '0')
			fail_upstream("test_sch bursts", index);
	osmo_ubit2sbit(soft, burst, SCH_BITS);
	memset(soft + 6, 0, 10);
	/* Only bit 0 of the last byte is written. Upstream zeroes that byte first. */
	if (sch_decode_record("upstream", soft, decoded) != 0 || (decoded[3] & 0xfe) != (FILL & 0xfe))
		fail_upstream("test_sch decode", index);
	decoded[3] &= 1;
	if (memcmp(decoded, expected, SCH_INFO_BYTES) || memcmp(decoded, info, SCH_INFO_BYTES))
		fail_upstream("test_sch decode", index);
}

/*
 * Replays test_sch and the 11-bit samples from coding_test.ok, and returns the SCH
 * blocks. Other tests print longer "Encoding:" lines and multi-line bit dumps.
 */
static size_t replay_upstream_output(const char *path, sbit_t samples[SAMPLES][RACH_BITS],
				     uint8_t sch[MAX_SCH][SCH_INFO_BYTES])
{
	char line[8192], bits[SCH_BITS + 1] = "";
	uint8_t info[SCH_INFO_BYTES], expected[SCH_INFO_BYTES];
	FILE *file = fopen(path, "r");
	size_t samples_seen = 0, sch_count = 0;
	int info_len = -1;

	if (!file) {
		perror(path);
		exit(EXIT_FAILURE);
	}
	while (fgets(line, sizeof(line), file)) {
		unsigned int ra11;

		line[strcspn(line, "\n")] = '\0';
		if (sscanf(line, "Decoded RA11: 0x%x", &ra11) == 1) {
			if (samples_seen == SAMPLES ||
			    rach_decode_record("upstream_sample", samples[samples_seen], 0x3f, true) != (int)ra11)
				fail_upstream("test_rach_11bit_sample", samples_seen);
			samples_seen++;
		} else if (!strncmp(line, "Encoding: ", 10)) {
			uint8_t any[256];

			info_len = osmo_hexparse(line + 10, any, sizeof(any));
			if (info_len == SCH_INFO_BYTES)
				memcpy(info, any, SCH_INFO_BYTES);
			bits[0] = '\0';
		} else if (info_len == SCH_INFO_BYTES && !strncmp(line, "U-Bits: ", 8)) {
			if (strlen(line + 8) != SCH_BITS || strspn(line + 8, "01") != SCH_BITS)
				fail_upstream("test_sch layout", sch_count);
			memcpy(bits, line + 8, sizeof(bits));
		} else if (info_len == SCH_INFO_BYTES && !strncmp(line, "Decoded: ", 9)) {
			if (osmo_hexparse(line + 9, expected, sizeof(expected)) != SCH_INFO_BYTES || !bits[0] ||
			    sch_count == MAX_SCH)
				fail_upstream("test_sch layout", sch_count);
			replay_sch(info, bits, expected, sch_count);
			memcpy(sch[sch_count++], info, SCH_INFO_BYTES);
			info_len = -1;
		}
	}
	fclose(file);
	if (samples_seen != SAMPLES || sch_count != 3) {
		fprintf(stderr, "expected 6 RA11 samples and 3 SCH blocks in %s\n", path);
		exit(EXIT_FAILURE);
	}
	return sch_count;
}

static void encode_cases(void)
{
	static const uint16_t ra8_out_of_range[] = { 0x100, 0x1a5, 0xffff };
	static const uint16_t ra11_out_of_range[] = { 0x800, 0xa5a5, 0xffff };
	static const uint8_t bsic_out_of_range[] = { 0x40, 0x80, 0xff };
	uint8_t info[SCH_INFO_BYTES];
	unsigned int bsic, bit, i, j;

	/* Every BSIC, with the same RA. */
	for (bsic = 0; bsic < 64; bsic++) {
		rach_encode_record("every_bsic", 0x5a, bsic, false, NULL);
		rach_encode_record("every_bsic", 0x5a5, bsic, true, NULL);
	}
	/* C takes the low 8 or 11 bits of the RA and the low 6 bits of the BSIC. */
	for (i = 0; i < ARRAY_SIZE(ra8_out_of_range); i++)
		rach_encode_record("ra_out_of_range", ra8_out_of_range[i], 0x1a, false, NULL);
	for (i = 0; i < ARRAY_SIZE(ra11_out_of_range); i++)
		rach_encode_record("ra_out_of_range", ra11_out_of_range[i], 0x1a, true, NULL);
	for (i = 0; i < ARRAY_SIZE(bsic_out_of_range); i++) {
		rach_encode_record("bsic_out_of_range", 0x5a, bsic_out_of_range[i], false, NULL);
		rach_encode_record("bsic_out_of_range", 0x5a5, bsic_out_of_range[i], true, NULL);
	}

	/* Every bit of the four bytes, including the seven past the 25 information bits. */
	for (bit = 0; bit < 8 * SCH_INFO_BYTES; bit++) {
		memset(info, 0, sizeof(info));
		info[bit / 8] = 1 << (bit % 8);
		sch_encode_record("walking_bit", info, NULL);
	}
	memset(info, 0xff, sizeof(info));
	sch_encode_record("all_ones", info, NULL);
	for (i = 0; i < 8; i++) {
		for (j = 0; j < sizeof(info); j++)
			info[j] = next_random() & 0xff;
		sch_encode_record("random", info, NULL);
	}
}

/* Applies the shared damage patterns to a clean block of len soft bits. */
#define DAMAGE_CASES 16
static int damage(unsigned int index, sbit_t *soft, const sbit_t *clean, size_t len, char *name, size_t size,
		  const char *kind)
{
	static const unsigned int flips[] = { 1, 2, 3, 4, 6, 8 };
	static const unsigned int erasures[] = { 4, 12 };
	static const int noise[] = { 48, 128 };
	unsigned int count, position;
	int value;

	memcpy(soft, clean, len);
	if (index < ARRAY_SIZE(flips) * SEEDS) {
		uint8_t flipped[SCH_BITS] = { 0 };

		for (count = 0; count < flips[index / SEEDS];) {
			position = next_random() % len;
			if (flipped[position])
				continue;
			flipped[position] = 1;
			soft[position] = -soft[position];
			count++;
		}
		snprintf(name, size, "%s_flips_%u", kind, flips[index / SEEDS]);
		return 1;
	}
	index -= ARRAY_SIZE(flips) * SEEDS;
	if (index < ARRAY_SIZE(erasures)) {
		for (count = 0; count < erasures[index]; count++)
			soft[next_random() % len] = 0;
		snprintf(name, size, "%s_erasures_%u", kind, erasures[index]);
		return 1;
	}
	index -= ARRAY_SIZE(erasures);
	if (index < ARRAY_SIZE(noise)) {
		for (position = 0; position < len; position++) {
			value = clean[position] / 2 + (int)(next_random() % (2 * noise[index] + 1)) - noise[index];
			soft[position] = value > 127 ? 127 : value < -127 ? -127 : value;
		}
		snprintf(name, size, "%s_noise_%d", kind, noise[index]);
		return 1;
	}
	return 0;
}

static void rach_decode_block(uint16_t ra, uint8_t bsic, bool is_11bit)
{
	static const int levels[] = { 127, 64, 8, 1 };
	const char *kind = is_11bit ? "rach11" : "rach8";
	ubit_t burst[RACH_BITS];
	sbit_t soft[RACH_BITS], clean[RACH_BITS];
	char name[48];
	unsigned int i;

	snprintf(name, sizeof(name), "%s_source", kind);
	rach_encode_record(name, ra, bsic, is_11bit, burst);
	soften(clean, burst, RACH_BITS, 127);
	for (i = 0; i < ARRAY_SIZE(levels); i++) {
		soften(soft, burst, RACH_BITS, levels[i]);
		snprintf(name, sizeof(name), "%s_clean_%d", kind, levels[i]);
		rach_decode_record(name, soft, bsic, is_11bit);
	}
	/* Each BSIC bit wrong, and the bits C ignores above the six. */
	for (i = 0; i < 6; i++) {
		snprintf(name, sizeof(name), "%s_wrong_bsic", kind);
		rach_decode_record(name, clean, bsic ^ (1 << i), is_11bit);
	}
	snprintf(name, sizeof(name), "%s_bsic_out_of_range", kind);
	rach_decode_record(name, clean, bsic | 0x40, is_11bit);
	rach_decode_record(name, clean, bsic | 0xc0, is_11bit);
	snprintf(name, sizeof(name), "%s_other_format", kind);
	rach_decode_record(name, clean, bsic, !is_11bit);
	for (i = 0; i < DAMAGE_CASES; i++)
		if (damage(i, soft, clean, RACH_BITS, name, sizeof(name), kind))
			rach_decode_record(name, soft, bsic, is_11bit);
}

static void sch_decode_block(const uint8_t *info)
{
	static const int levels[] = { 127, 64, 8, 1 };
	ubit_t burst[SCH_BITS];
	sbit_t soft[SCH_BITS], clean[SCH_BITS];
	char name[48];
	unsigned int i;

	sch_encode_record("sch_source", info, burst);
	soften(clean, burst, SCH_BITS, 127);
	for (i = 0; i < ARRAY_SIZE(levels); i++) {
		soften(soft, burst, SCH_BITS, levels[i]);
		snprintf(name, sizeof(name), "sch_clean_%d", levels[i]);
		sch_decode_record(name, soft, NULL);
	}
	for (i = 0; i < DAMAGE_CASES; i++)
		if (damage(i, soft, clean, SCH_BITS, name, sizeof(name), "sch"))
			sch_decode_record(name, soft, NULL);
}

static void decode_cases(sbit_t samples[SAMPLES][RACH_BITS], uint8_t sch[MAX_SCH][SCH_INFO_BYTES],
			 size_t sch_count)
{
	static const uint8_t bsics[] = { 0x3f, 0x00, 0x1a };
	uint8_t info[SCH_INFO_BYTES];
	sbit_t soft[SCH_BITS];
	unsigned int i, j, run;

	for (i = 0; i < ARRAY_SIZE(bsics); i++) {
		rach_decode_block(next_random() & 0xff, bsics[i], false);
		rach_decode_block(next_random() & 0x7ff, bsics[i], true);
	}
	rach_decode_block(0x00, 0x2d, false);
	rach_decode_block(0xff, 0x2d, false);
	rach_decode_block(0x000, 0x2d, true);
	rach_decode_block(0x7ff, 0x2d, true);
	/* The real 11-bit bursts with each other BSIC bit, and as 8-bit bursts. */
	for (i = 0; i < SAMPLES; i++) {
		rach_decode_record("sample_wrong_bsic", samples[i], 0x3f ^ (1 << (i % 6)), true);
		rach_decode_record("sample_other_format", samples[i], 0x3f, false);
	}

	for (i = 0; i < sch_count; i++)
		sch_decode_block(sch[i]);
	for (i = 0; i < 2; i++) {
		for (j = 0; j < sizeof(info); j++)
			info[j] = next_random() & 0xff;
		info[3] &= 1;
		sch_decode_block(info);
	}

	memset(soft, 0, sizeof(soft));
	rach_decode_record("all_zero", soft, 0x3f, false);
	rach_decode_record("all_zero", soft, 0x3f, true);
	sch_decode_record("all_zero", soft, NULL);
	memset(soft, -127, sizeof(soft));
	rach_decode_record("all_negative", soft, 0x3f, false);
	rach_decode_record("all_negative", soft, 0x3f, true);
	sch_decode_record("all_negative", soft, NULL);
	for (run = 0; run < 8; run++) {
		for (i = 0; i < SCH_BITS; i++)
			soft[i] = (int)(next_random() % 255) - 127;
		rach_decode_record("random_soft", soft, 0x3f, run & 1);
		sch_decode_record("random_soft", soft, NULL);
	}
}

int main(int argc, char **argv)
{
	sbit_t samples[SAMPLES][RACH_BITS];
	uint8_t sch[MAX_SCH][SCH_INFO_BYTES];
	size_t sch_count;

	if (argc != 3) {
		fprintf(stderr, "usage: %s coding_test.ok coding_test.c\n", argv[0]);
		return EXIT_FAILURE;
	}
#ifdef RACH_SCH_BACKEND
	osmo_conv_init();
	FORCE(RACH_SCH_BACKEND);
#endif
	seed = 0x05034600;

	printf("{\"schema\":\"gsm0503-rach-sch-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	upstream_samples(argv[2], samples);
	replay_rach();
	sch_count = replay_upstream_output(argv[1], samples, sch);
	encode_cases();
	decode_cases(samples, sch, sch_count);
	return EXIT_SUCCESS;
}
