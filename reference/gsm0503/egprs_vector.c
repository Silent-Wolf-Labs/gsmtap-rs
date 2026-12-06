/*
 * Reference harness for libosmocoding's GSM 05.03 EGPRS PDTCH coding, MCS-1 to MCS-9.
 *
 * Calls the public API directly and writes NDJSON: a metadata line, then one record per
 * call. The first argument is upstream's coding_test.ok; its EGPRS test_pdtch block is
 * replayed and the run fails if a result differs from the file.
 *
 * C encodes only downlink blocks and decodes only uplink ones, so the uplink bursts the
 * decode records take are built here from C's exported pieces: the header and data
 * convolutional codes, gsm0503_mcs_crc8_hdr and gsm0503_mcs_crc12, the puncturing
 * tables, the uplink interleavers and burst maps and gsm0503_mcs5_burst_swap. They are
 * inputs, not observations. Only the MCS-1 P1 puncturing differs from C's table: it
 * transmits C(73) and not C(71), as 3GPP TS 45.003 5.1.5.1.4 does, so the inputs are
 * the bursts a mobile following the specification sends.
 *
 * Blocks are packed bytes, bit 1 of octet 1 first, as the C API takes them.
 *
 * Building with -DEGPRS_BACKEND=gen, sse or sse_avx replaces the library's decoder
 * with the unchanged pinned source, forced to that backend. The runner uses this only
 * to compare backends. Fixtures come from the linked library.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <osmocom/coding/gsm0503_coding.h>
#include <osmocom/coding/gsm0503_interleaving.h>
#include <osmocom/coding/gsm0503_mapping.h>
#include <osmocom/coding/gsm0503_parity.h>
#include <osmocom/coding/gsm0503_tables.h>
#include <osmocom/core/bits.h>
#include <osmocom/core/conv.h>
#include <osmocom/core/crcgen.h>
#include <osmocom/core/utils.h>
#include <osmocom/gsm/gsm0503.h>
#include <osmocom/gsm/protocol/gsm_44_060.h>

#ifdef EGPRS_BACKEND
#include "conv_acc.c"
#define FORCE_(simd) INIT_POINTERS(simd)
#define FORCE(simd) FORCE_(simd)
#endif

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define BURST_BITS 116
#define BURST_DATA_BITS 114
#define PSK_BURST_BITS 348
#define GMSK_LEN GSM0503_GPRS_BURSTS_NBITS
#define PSK_LEN GSM0503_EGPRS_BURSTS_NBITS
#define MAX_DL 154
#define MAX_UL 155
#define MAX_INPUT (2 * PSK_LEN)
#define GUARD 4
#define FILL 0xa5
#define UPSTREAM_FILL 0x23
#define SEEDS 2

/* What the coder needs of each MCS, from 3GPP TS 45.003 5.1.5 to 5.1.13. */
struct mcs {
	int type;
	int dl_len;
	int ul_len;
	/* Uplink header bits, without parity. */
	int ul_hdr;
	/* Data bits of one block, without parity; MCS-7 to MCS-9 carry two. */
	int data;
	const struct osmo_conv_code *code;
};

static const struct mcs mcs_table[] = {
	[EGPRS_MCS1] = { EGPRS_HDR_TYPE3, 27, 27, 31, 178, &gsm0503_mcs1 },
	[EGPRS_MCS2] = { EGPRS_HDR_TYPE3, 33, 33, 31, 226, &gsm0503_mcs2 },
	[EGPRS_MCS3] = { EGPRS_HDR_TYPE3, 42, 42, 31, 298, &gsm0503_mcs3 },
	[EGPRS_MCS4] = { EGPRS_HDR_TYPE3, 49, 49, 31, 354, &gsm0503_mcs4 },
	[EGPRS_MCS5] = { EGPRS_HDR_TYPE2, 60, 61, 37, 450, &gsm0503_mcs5 },
	[EGPRS_MCS6] = { EGPRS_HDR_TYPE2, 78, 79, 37, 594, &gsm0503_mcs6 },
	[EGPRS_MCS7] = { EGPRS_HDR_TYPE1, 118, 119, 46, 450, &gsm0503_mcs7 },
	[EGPRS_MCS8] = { EGPRS_HDR_TYPE1, 142, 143, 46, 546, &gsm0503_mcs8 },
	[EGPRS_MCS9] = { EGPRS_HDR_TYPE1, 154, 155, 46, 594, &gsm0503_mcs9 },
};

/* Where each header type's CPS field starts in a downlink and an uplink block, and its
 * width: 3GPP TS 44.060 10.3a.3 and 10.3a.4. */
static const int cps_dl_offset[] = { [EGPRS_HDR_TYPE1] = 35, [EGPRS_HDR_TYPE2] = 25, [EGPRS_HDR_TYPE3] = 25 };
static const int cps_ul_offset[] = { [EGPRS_HDR_TYPE1] = 32, [EGPRS_HDR_TYPE2] = 22, [EGPRS_HDR_TYPE3] = 22 };
static const int cps_width[] = { [EGPRS_HDR_TYPE1] = 5, [EGPRS_HDR_TYPE2] = 3, [EGPRS_HDR_TYPE3] = 4 };
/* The MCS whose coding a header type's blocks share, for CPS values naming none. */
static const int type_mcs[] = { [EGPRS_HDR_TYPE1] = EGPRS_MCS7, [EGPRS_HDR_TYPE2] = EGPRS_MCS5,
				[EGPRS_HDR_TYPE3] = EGPRS_MCS1 };

static uint8_t mcs1_p1_spec[588];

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

static void random_block(uint8_t *data, int len)
{
	int i;

	for (i = 0; i < len; i++)
		data[i] = next_random() & 0xff;
}

/* Sets bits offset to offset + width - 1, bit 1 of octet 1 first, to value, its least
 * significant bit first, as 3GPP TS 44.060 10.0b.3.2 maps EGPRS fields. */
static void set_field(uint8_t *data, int offset, int width, unsigned int value)
{
	int i;

	for (i = 0; i < width; i++) {
		int bit = offset + i;

		if (value >> i & 1)
			data[bit / 8] |= 1 << (bit % 8);
		else
			data[bit / 8] &= ~(1 << (bit % 8));
	}
}

/* The CPS value for an MCS and its puncturing, from C's own table. */
static int cps_bits(int mcs, int p0, int p1)
{
	struct egprs_cps cps;
	int bits;

	for (bits = 0; bits < 32; bits++)
		if (!egprs_get_cps(&cps, mcs_table[mcs].type, bits) && cps.mcs == mcs && cps.p[0] == p0 &&
		    (mcs < EGPRS_MCS7 || cps.p[1] == p1))
			return bits;
	fprintf(stderr, "no CPS for MCS-%d\n", mcs);
	exit(EXIT_FAILURE);
}

/* The MCS a CPS value names, or -1. */
static int cps_mcs(int type, int bits, int *p0, int *p1)
{
	struct egprs_cps cps;

	if (egprs_get_cps(&cps, type, bits) || cps.mcs < EGPRS_MCS1 || cps.mcs > EGPRS_MCS9)
		return -1;
	*p0 = cps.p[0];
	*p1 = cps.p[1];
	return cps.mcs;
}

static const uint8_t *data_puncture(int mcs, int p)
{
	static const uint8_t *const tables[][3] = {
		[EGPRS_MCS1] = { mcs1_p1_spec, gsm0503_puncture_mcs1_p2, NULL },
		[EGPRS_MCS2] = { gsm0503_puncture_mcs2_p1, gsm0503_puncture_mcs2_p2, NULL },
		[EGPRS_MCS3] = { gsm0503_puncture_mcs3_p1, gsm0503_puncture_mcs3_p2, gsm0503_puncture_mcs3_p3 },
		[EGPRS_MCS4] = { gsm0503_puncture_mcs4_p1, gsm0503_puncture_mcs4_p2, gsm0503_puncture_mcs4_p3 },
		[EGPRS_MCS5] = { gsm0503_puncture_mcs5_p1, gsm0503_puncture_mcs5_p2, NULL },
		[EGPRS_MCS6] = { gsm0503_puncture_mcs6_p1, gsm0503_puncture_mcs6_p2, NULL },
		[EGPRS_MCS7] = { gsm0503_puncture_mcs7_p1, gsm0503_puncture_mcs7_p2, gsm0503_puncture_mcs7_p3 },
		[EGPRS_MCS8] = { gsm0503_puncture_mcs8_p1, gsm0503_puncture_mcs8_p2, gsm0503_puncture_mcs8_p3 },
		[EGPRS_MCS9] = { gsm0503_puncture_mcs9_p1, gsm0503_puncture_mcs9_p2, gsm0503_puncture_mcs9_p3 },
	};

	if (!tables[mcs][p]) {
		fprintf(stderr, "no P%d for MCS-%d\n", p + 1, mcs);
		exit(EXIT_FAILURE);
	}
	return tables[mcs][p];
}

/* Codes, punctures and returns the length of one uplink data block. */
static int ul_data(ubit_t *c, const uint8_t *block, int mcs, int p, int half)
{
	const struct mcs *info = &mcs_table[mcs];
	const uint8_t *puncture = data_puncture(mcs, p);
	ubit_t u[612], coded[1836];
	int i, j, len;

	osmo_pbit2ubit_ext(u, 0, block, info->ul_hdr + half * info->data, info->data, 1);
	osmo_crc16gen_set_bits(&gsm0503_mcs_crc12, u, info->data, u + info->data);
	len = osmo_conv_encode(info->code, u, coded);
	for (i = 0, j = 0; i < len; i++)
		if (!puncture[i])
			c[j++] = coded[i];
	return j;
}

static void ul_header(ubit_t *hc, const uint8_t *block, int type)
{
	static const struct osmo_conv_code *const codes[] = {
		[EGPRS_HDR_TYPE1] = &gsm0503_mcs7_ul_hdr,
		[EGPRS_HDR_TYPE2] = &gsm0503_mcs5_ul_hdr,
		[EGPRS_HDR_TYPE3] = &gsm0503_mcs1_ul_hdr,
	};
	static const uint8_t *const punctures[] = {
		[EGPRS_HDR_TYPE1] = gsm0503_puncture_mcs7_ul_hdr,
		[EGPRS_HDR_TYPE2] = NULL,
		[EGPRS_HDR_TYPE3] = gsm0503_puncture_mcs1_ul_hdr,
	};
	int bits = mcs_table[type_mcs[type]].ul_hdr;
	ubit_t upp[54], coded[162];
	int i, j, len;

	osmo_pbit2ubit_ext(upp, 0, block, 0, bits, 1);
	osmo_crc8gen_set_bits(&gsm0503_mcs_crc8_hdr, upp, bits, upp + bits);
	len = osmo_conv_encode(codes[type], upp, coded);
	if (!punctures[type]) {
		/* MCS-5 and MCS-6: the last coded bit is sent twice. */
		memcpy(hc, coded, len);
		hc[len] = coded[len - 1];
		return;
	}
	for (i = 0, j = 0; i < len; i++)
		if (!punctures[type][i])
			hc[j++] = coded[i];
}

/* Maps coded header and data onto uplink bursts, from which the decoder reads them. */
static int ul_map(ubit_t *bursts, int mcs, const ubit_t *hc, const ubit_t *c1, const ubit_t *c2)
{
	ubit_t iB[4 * BURST_DATA_BITS], hi[160], di[1248];
	int i;

	switch (mcs_table[mcs].type) {
	case EGPRS_HDR_TYPE3:
		gsm0503_mcs1_ul_interleave(hc, c1, iB);
		for (i = 0; i < 4; i++)
			gsm0503_xcch_burst_map(&iB[i * BURST_DATA_BITS], &bursts[i * BURST_BITS],
					       &gsm0503_pdtch_hl_hn_ubit[3][2 * i],
					       &gsm0503_pdtch_hl_hn_ubit[3][2 * i + 1]);
		return GMSK_LEN;
	case EGPRS_HDR_TYPE2:
		gsm0503_mcs5_ul_interleave(hc, c1, hi, di);
		for (i = 0; i < 4; i++) {
			gsm0503_mcs5_ul_burst_map(di, &bursts[i * PSK_BURST_BITS], hi, i);
			gsm0503_mcs5_burst_swap((sbit_t *)&bursts[i * PSK_BURST_BITS]);
		}
		return PSK_LEN;
	default:
		if (mcs == EGPRS_MCS7)
			gsm0503_mcs7_ul_interleave(hc, c1, c2, hi, di);
		else
			gsm0503_mcs8_ul_interleave(hc, c1, c2, hi, di);
		for (i = 0; i < 4; i++) {
			gsm0503_mcs7_ul_burst_map(di, &bursts[i * PSK_BURST_BITS], hi, i);
			gsm0503_mcs5_burst_swap((sbit_t *)&bursts[i * PSK_BURST_BITS]);
		}
		return PSK_LEN;
	}
}

/* Codes an uplink block with the MCS and puncturing its header's CPS field names, or for
 * a CPS value naming none, with the coding of its header type. */
static int ul_encode(ubit_t *bursts, const uint8_t *block, int type)
{
	ubit_t hc[160], c1[1248], c2[612];
	int bits = 0, i, mcs, p0 = 0, p1 = 0;

	for (i = 0; i < cps_width[type]; i++)
		bits |= (block[(cps_ul_offset[type] + i) / 8] >> ((cps_ul_offset[type] + i) % 8) & 1) << i;
	mcs = cps_mcs(type, bits, &p0, &p1);
	if (mcs < 0)
		mcs = type_mcs[type], p0 = p1 = EGPRS_CPS_P1;
	ul_header(hc, block, type);
	ul_data(c1, block, mcs, p0, 0);
	if (mcs >= EGPRS_MCS7)
		ul_data(c2, block, mcs, p1, 1);
	return ul_map(bursts, mcs, hc, c1, c2);
}

/* Burst positions an uplink block's header takes: those that change when only the
 * coded header does. */
static void header_positions(uint8_t *positions, int mcs)
{
	ubit_t hc[160], c1[1248], c2[612], zero[MAX_INPUT], one[MAX_INPUT];
	int i, len;

	memset(c1, 0, sizeof(c1));
	memset(c2, 0, sizeof(c2));
	memset(hc, 0, sizeof(hc));
	len = ul_map(zero, mcs, hc, c1, c2);
	memset(hc, 1, sizeof(hc));
	ul_map(one, mcs, hc, c1, c2);
	for (i = 0; i < len; i++)
		positions[i] = zero[i] != one[i];
}

/* Burst positions of the first (half 0), second (half 1) or both (half -1) data blocks. */
static void data_positions(uint8_t *positions, int mcs, int half)
{
	ubit_t hc[160], c1[1248], c2[612], zero[MAX_INPUT], one[MAX_INPUT];
	int i, len;

	memset(hc, 0, sizeof(hc));
	memset(c1, 0, sizeof(c1));
	memset(c2, 0, sizeof(c2));
	len = ul_map(zero, mcs, hc, c1, c2);
	if (half != 1)
		memset(c1, 1, sizeof(c1));
	if (half != 0)
		memset(c2, 1, sizeof(c2));
	ul_map(one, mcs, hc, c1, c2);
	for (i = 0; i < len; i++)
		positions[i] = zero[i] != one[i];
}

/* Stealing flag positions: those that neither header nor data take. */
static void flag_positions(uint8_t *positions, int mcs)
{
	uint8_t header[MAX_INPUT], data[MAX_INPUT];
	int i, len = mcs_table[mcs].type == EGPRS_HDR_TYPE3 ? GMSK_LEN : PSK_LEN;

	header_positions(header, mcs);
	data_positions(data, mcs, -1);
	for (i = 0; i < len; i++)
		positions[i] = !header[i] && !data[i];
}

/* Encodes into bursts that start as FILL and records the call. */
static int encode_record(const char *name, const uint8_t *data, int len, ubit_t *bursts)
{
	ubit_t recorded[PSK_LEN + GUARD];
	int rc;

	memset(recorded, FILL, sizeof(recorded));
	rc = gsm0503_pdtch_egprs_encode(recorded, data, len);
	printf("{\"kind\":\"encode\",\"case\":\"%s\",\"len\":%d", name, len);
	hex("data", data, len);
	printf(",\"rc\":%d", rc);
	hex("bursts", recorded, (rc == GMSK_LEN ? GMSK_LEN : PSK_LEN) + GUARD);
	printf("}\n");
	if (bursts && rc > 0)
		memcpy(bursts, recorded, rc);
	return rc;
}

/* Decodes into a destination that starts as FILL, with both counters set. */
static int decode_record(const char *name, const sbit_t *soft, int nbits)
{
	uint8_t data[MAX_UL + GUARD];
	int n_errors = -1, n_bits_total = -1, rc;

	memset(data, FILL, sizeof(data));
	rc = gsm0503_pdtch_egprs_decode(data, soft, nbits, NULL, &n_errors, &n_bits_total);
	printf("{\"kind\":\"decode\",\"case\":\"%s\",\"nbits\":%d", name, nbits);
	hex("input", soft, nbits);
	printf(",\"rc\":%d,\"n_errors\":%d,\"n_bits_total\":%d", rc, n_errors, n_bits_total);
	hex("data", data, sizeof(data));
	printf("}\n");
	return rc;
}

static void soften(sbit_t *soft, const ubit_t *bursts, int len, int level)
{
	int i;

	for (i = 0; i < len; i++)
		soft[i] = bursts[i] ? -level : level;
}

static void fail_upstream(const char *what)
{
	fprintf(stderr, "differs from upstream output: %s\n", what);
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
		if (row >= 4)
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

/*
 * Replays the EGPRS test_pdtch() block: upstream checks the encoded bursts, then that
 * the uplink decoder rejects them with -EIO.
 */
static void upstream(const char *path)
{
	char line[8192];
	FILE *file = fopen(path, "r");
	uint8_t block[256];
	ubit_t expected[GMSK_LEN], bursts[PSK_LEN];
	sbit_t soft[GMSK_LEN];
	int len = -1, found = 0, rc;

	if (!file) {
		perror(path);
		exit(EXIT_FAILURE);
	}
	while (fgets(line, sizeof(line), file)) {
		line[strcspn(line, "\n")] = '\0';
		if (!strncmp(line, "Encoding: ", 10)) {
			len = osmo_hexparse(line + 10, block, sizeof(block));
		} else if (!strcmp(line, "U-Bits:") && len == mcs_table[EGPRS_MCS1].dl_len) {
			if (parse_rows(file, expected) != 4 || found++)
				fail_upstream("test_pdtch layout");
			memset(bursts, UPSTREAM_FILL, sizeof(bursts));
			if (gsm0503_pdtch_egprs_encode(bursts, block, len) != GMSK_LEN ||
			    memcmp(bursts, expected, GMSK_LEN))
				fail_upstream("test_pdtch EGPRS bursts");
			encode_record("upstream", block, len, NULL);
			osmo_ubit2sbit(soft, bursts, GMSK_LEN);
			rc = decode_record("upstream", soft, GMSK_LEN);
			if (rc != -EIO)
				fail_upstream("test_pdtch EGPRS decode");
		}
	}
	fclose(file);
	if (found != 1) {
		fprintf(stderr, "expected one EGPRS test_pdtch block in %s\n", path);
		exit(EXIT_FAILURE);
	}
}

/* A random downlink block with the given CPS value. */
static void dl_block(uint8_t *data, int mcs, int type, int cps)
{
	random_block(data, mcs_table[mcs].dl_len);
	set_field(data, cps_dl_offset[type], cps_width[type], cps);
}

static void encode_cases(void)
{
	static const int invalid[] = { 0, 1, 26, 28, 48, 50, 59, 61, 77, 79, 117, 119, 141, 143, 153, 155, 255 };
	uint8_t data[256];
	char name[48];
	int mcs, type, cps, usf, bit, header_end;
	size_t i;

	/* Every CPS value with every length of its header type. */
	for (mcs = EGPRS_MCS1; mcs <= EGPRS_MCS9; mcs++) {
		type = mcs_table[mcs].type;
		for (cps = 0; cps < 1 << cps_width[type]; cps++) {
			dl_block(data, mcs, type, cps);
			snprintf(name, sizeof(name), "cps_mcs%d_%d", mcs, cps);
			encode_record(name, data, mcs_table[mcs].dl_len, NULL);
		}
	}
	/* Each USF. */
	for (mcs = EGPRS_MCS1; mcs <= EGPRS_MCS9; mcs++) {
		dl_block(data, mcs, mcs_table[mcs].type, cps_bits(mcs, EGPRS_CPS_P1, EGPRS_CPS_P1));
		snprintf(name, sizeof(name), "usf_mcs%d", mcs);
		for (usf = 0; usf < 8; usf++) {
			set_field(data, 0, 3, usf);
			encode_record(name, data, mcs_table[mcs].dl_len, NULL);
		}
	}
	/* Each header bit but the CPS field's, then data bits spread over the block, the
	 * spare bits of the last octet included. */
	for (mcs = EGPRS_MCS1; mcs <= EGPRS_MCS9; mcs++) {
		int len = mcs_table[mcs].dl_len;

		type = mcs_table[mcs].type;
		cps = cps_bits(mcs, EGPRS_CPS_P1, EGPRS_CPS_P1);
		header_end = cps_dl_offset[type] + cps_width[type] + (type == EGPRS_HDR_TYPE3 ? 2 : 0);
		snprintf(name, sizeof(name), "walking_bit_mcs%d", mcs);
		for (bit = 0; bit < 8 * len; bit++) {
			int in_header = mcs == type_mcs[type] && bit < header_end;
			int sampled = bit >= header_end && (bit % 61 == mcs || bit == header_end || bit >= 8 * len - 2);

			if (bit >= cps_dl_offset[type] && bit < cps_dl_offset[type] + cps_width[type])
				continue;
			if (!in_header && !sampled)
				continue;
			memset(data, 0, sizeof(data));
			set_field(data, cps_dl_offset[type], cps_width[type], cps);
			data[bit / 8] ^= 1 << (bit % 8);
			encode_record(name, data, len, NULL);
		}
	}
	random_block(data, sizeof(data));
	for (i = 0; i < ARRAY_SIZE(invalid); i++)
		encode_record("invalid_length", data, invalid[i], NULL);
}

/* The coding an impaired block of each MCS uses: MCS-1 with P2, as its P1 differs. */
static const int impaired_p[][2] = {
	[EGPRS_MCS1] = { EGPRS_CPS_P2, 0 },
	[EGPRS_MCS2] = { EGPRS_CPS_P2, 0 },
	[EGPRS_MCS3] = { EGPRS_CPS_P3, 0 },
	[EGPRS_MCS4] = { EGPRS_CPS_P2, 0 },
	[EGPRS_MCS5] = { EGPRS_CPS_P2, 0 },
	[EGPRS_MCS6] = { EGPRS_CPS_P1, 0 },
	[EGPRS_MCS7] = { EGPRS_CPS_P1, EGPRS_CPS_P2 },
	[EGPRS_MCS8] = { EGPRS_CPS_P3, EGPRS_CPS_P1 },
	[EGPRS_MCS9] = { EGPRS_CPS_P3, EGPRS_CPS_P3 },
};

/* A random uplink block with the given CPS value, coded into bursts. */
static int ul_block(ubit_t *bursts, uint8_t *data, int mcs, int type, int cps)
{
	random_block(data, mcs_table[mcs].ul_len);
	set_field(data, cps_ul_offset[type], cps_width[type], cps);
	return ul_encode(bursts, data, type);
}

static void flip_random(sbit_t *soft, const uint8_t *allowed, int len, unsigned int flips)
{
	uint8_t flipped[MAX_INPUT] = { 0 };
	unsigned int count;

	for (count = 0; count < flips;) {
		int position = next_random() % len;

		if (flipped[position] || (allowed && !allowed[position]))
			continue;
		flipped[position] = 1;
		soft[position] = -soft[position];
		count++;
	}
}

static void erase(sbit_t *soft, const uint8_t *positions, int len)
{
	int i;

	for (i = 0; i < len; i++)
		if (positions[i])
			soft[i] = 0;
}

/* Decodes one block of an MCS in many conditions. */
static void decode_block(int mcs)
{
	static const int levels[] = { 64, 8, 1 };
	static const unsigned int erased[][4] = { { 1, 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 0, 0 } };
	static const int noise[] = { 32, 96, 192 };
	const struct mcs *info = &mcs_table[mcs];
	int type = info->type, scale = type == EGPRS_HDR_TYPE3 ? 1 : 3;
	unsigned int flips[] = { 16, 48, 96 };
	uint8_t data[MAX_UL], positions[MAX_INPUT];
	ubit_t bursts[PSK_LEN];
	sbit_t soft[MAX_INPUT], clean[MAX_INPUT];
	char name[48];
	size_t i;
	int len, burst_len, run, position, value;

	len = ul_block(bursts, data, mcs, type, cps_bits(mcs, impaired_p[mcs][0], impaired_p[mcs][1]));
	burst_len = len / 4;
	soften(clean, bursts, len, 127);
	snprintf(name, sizeof(name), "mcs%d_clean_127", mcs);
	decode_record(name, clean, len);
	for (i = 0; i < ARRAY_SIZE(levels); i++) {
		soften(soft, bursts, len, levels[i]);
		snprintf(name, sizeof(name), "mcs%d_clean_%d", mcs, levels[i]);
		decode_record(name, soft, len);
	}
	for (i = 0; i < ARRAY_SIZE(erased); i++) {
		size_t burst;

		memcpy(soft, clean, len);
		for (burst = 0; burst < 4; burst++)
			if (erased[i][burst])
				memset(soft + burst * burst_len, 0, burst_len);
		snprintf(name, sizeof(name), "mcs%d_erased_bursts_%zu", mcs, i);
		decode_record(name, soft, len);
	}
	for (i = 0; i < ARRAY_SIZE(flips); i++)
		for (run = 0; run < SEEDS; run++) {
			memcpy(soft, clean, len);
			flip_random(soft, NULL, len, flips[i] * scale);
			snprintf(name, sizeof(name), "mcs%d_flips_%u", mcs, flips[i] * scale);
			decode_record(name, soft, len);
		}
	for (i = 0; i < ARRAY_SIZE(noise); i++)
		for (run = 0; run < SEEDS; run++) {
			soften(soft, bursts, len, 64);
			for (position = 0; position < len; position++) {
				value = soft[position] + (int)(next_random() % (2 * noise[i] + 1)) - noise[i];
				soft[position] = value > 127 ? 127 : value < -127 ? -127 : value;
			}
			snprintf(name, sizeof(name), "mcs%d_noise_%d", mcs, noise[i]);
			decode_record(name, soft, len);
		}
	for (run = 0; run < SEEDS; run++) {
		memcpy(soft, clean, len);
		for (position = 0; position < 150 * scale; position++)
			soft[next_random() % len] = 0;
		snprintf(name, sizeof(name), "mcs%d_erasures_%d", mcs, 150 * scale);
		decode_record(name, soft, len);
	}
	/* The header alone, then the data alone. */
	header_positions(positions, mcs);
	memcpy(soft, clean, len);
	erase(soft, positions, len);
	snprintf(name, sizeof(name), "mcs%d_header_erased", mcs);
	decode_record(name, soft, len);
	for (run = 0; run < SEEDS; run++) {
		memcpy(soft, clean, len);
		flip_random(soft, positions, len, 12);
		snprintf(name, sizeof(name), "mcs%d_header_flips_12", mcs);
		decode_record(name, soft, len);
	}
	data_positions(positions, mcs, -1);
	memcpy(soft, clean, len);
	erase(soft, positions, len);
	snprintf(name, sizeof(name), "mcs%d_data_erased", mcs);
	decode_record(name, soft, len);
	if (mcs >= EGPRS_MCS7) {
		for (run = 0; run < 2; run++) {
			data_positions(positions, mcs, run);
			memcpy(soft, clean, len);
			erase(soft, positions, len);
			snprintf(name, sizeof(name), "mcs%d_half%d_erased", mcs, run + 1);
			decode_record(name, soft, len);
		}
	}
	/* The decoder doesn't read the stealing flags. */
	flag_positions(positions, mcs);
	memcpy(soft, clean, len);
	for (position = 0; position < len; position++)
		if (positions[position])
			soft[position] = -soft[position];
	snprintf(name, sizeof(name), "mcs%d_flags_inverted", mcs);
	decode_record(name, soft, len);
}

static void decode_cases(void)
{
	static const int invalid[] = { 0, 1, 463, 465, 696, 1391, 1393, 2784 };
	uint8_t data[MAX_UL];
	ubit_t bursts[PSK_LEN];
	sbit_t soft[MAX_INPUT];
	char name[48];
	int type, cps, mcs, p0, p1, len, run, position;
	size_t i;

	/* Every CPS value of every header type, clean. */
	for (type = EGPRS_HDR_TYPE3; type >= EGPRS_HDR_TYPE1; type--)
		for (cps = 0; cps < 1 << cps_width[type]; cps++) {
			mcs = cps_mcs(type, cps, &p0, &p1);
			len = ul_block(bursts, data, mcs < 0 ? type_mcs[type] : mcs, type, cps);
			soften(soft, bursts, len, 127);
			snprintf(name, sizeof(name), "cps_type%d_%d", type + 1, cps);
			decode_record(name, soft, len);
		}
	for (mcs = EGPRS_MCS1; mcs <= EGPRS_MCS9; mcs++)
		decode_block(mcs);
	/* Downlink bursts, which upstream's test also gives the uplink decoder. */
	for (mcs = EGPRS_MCS1; mcs <= EGPRS_MCS9; mcs++) {
		dl_block(data, mcs, mcs_table[mcs].type, cps_bits(mcs, EGPRS_CPS_P1, EGPRS_CPS_P1));
		snprintf(name, sizeof(name), "downlink_mcs%d", mcs);
		len = gsm0503_pdtch_egprs_encode(bursts, data, mcs_table[mcs].dl_len);
		soften(soft, bursts, len, 127);
		decode_record(name, soft, len);
	}
	memset(soft, 0, sizeof(soft));
	for (i = 0; i < ARRAY_SIZE(invalid); i++)
		decode_record("invalid_length", soft, invalid[i]);
	for (len = GMSK_LEN; len <= PSK_LEN; len += PSK_LEN - GMSK_LEN) {
		memset(soft, 0, len);
		decode_record("all_zero", soft, len);
		memset(soft, -127, len);
		decode_record("all_negative", soft, len);
		memset(soft, 127, len);
		decode_record("all_positive", soft, len);
		for (run = 0; run < 4; run++) {
			for (position = 0; position < len; position++)
				soft[position] = (int)(next_random() % 255) - 127;
			decode_record("random_soft", soft, len);
		}
	}
}

int main(int argc, char **argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s coding_test.ok\n", argv[0]);
		return EXIT_FAILURE;
	}
#ifdef EGPRS_BACKEND
	osmo_conv_init();
	FORCE(EGPRS_BACKEND);
#endif
	seed = 0x0503e095;
	memcpy(mcs1_p1_spec, gsm0503_puncture_mcs1_p1, sizeof(mcs1_p1_spec));
	mcs1_p1_spec[71] = 1;
	mcs1_p1_spec[73] = 0;

	printf("{\"schema\":\"gsm0503-egprs-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	upstream(argv[1]);
	encode_cases();
	decode_cases();
	return EXIT_SUCCESS;
}
