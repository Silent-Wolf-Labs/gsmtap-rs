/*
 * Reference harness for libosmocodec's FR, EFR and HR comfort noise (SID) helpers
 * (gsm610.c, gsm660.c, gsm620.c, hr_sid_class.c) and their silence and homing frames.
 *
 * Calls the public API directly and writes NDJSON: a metadata line, then one
 * record per frame, table or call. Frames that a call changes start in a buffer
 * filled with FILL and are recorded with GUARD bytes past the frame.
 *
 * It replays upstream's codec_fr_sid_test, codec_efr_sid_test and
 * codec_hr_sid_test inputs, and the FR and HR SID checks of codec_test, and
 * exits with an error unless every result matches the .ok file.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <osmocom/codec/codec.h>
#include <osmocom/core/bits.h>
#include <osmocom/core/prbs.h>
#include <osmocom/core/utils.h>

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define GUARD 4
#define FILL 0xa5
#define MAX_BYTES GSM_FR_BYTES
#define MAX_BITS (MAX_BYTES * 8)
#define HR_BITS (GSM_HR_BYTES * 8)
#define HR_BYTES_TIDSP (GSM_HR_BYTES + 1)

enum codec { FR, EFR, HR };

static const char *const codec_names[] = { "fr", "efr", "hr" };
static const size_t frame_bytes[] = { GSM_FR_BYTES, GSM_EFR_BYTES, GSM_HR_BYTES };

/* The SID field of each codec, found by flipping one bit of a perfect SID frame at a
 * time and asking the codec's check. */
static unsigned int sid_field[3][MAX_BITS];
static unsigned int sid_field_len[3];

static void fail(const char *what)
{
	fprintf(stderr, "sid_vector: %s\n", what);
	exit(1);
}

static void hex(const uint8_t *bytes, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++)
		printf("%02x", bytes[i]);
}

static void flip(uint8_t *frame, unsigned int bit)
{
	frame[bit / 8] ^= 0x80 >> (bit % 8);
}

static bool check(enum codec codec, const uint8_t *payload, size_t len)
{
	switch (codec) {
	case FR:
		return osmo_fr_check_sid(payload, len);
	case EFR:
		return osmo_efr_check_sid(payload, len);
	default:
		return osmo_hr_check_sid(payload, len);
	}
}

static int classify(enum codec codec, const uint8_t *frame, bool bci, bool *bfi)
{
	switch (codec) {
	case FR:
		return osmo_fr_sid_classify(frame);
	case EFR:
		return osmo_efr_sid_classify(frame);
	default:
		return osmo_hr_sid_classify(frame, bci, bfi);
	}
}

static void reset(enum codec codec, uint8_t *frame)
{
	switch (codec) {
	case FR:
		osmo_fr_sid_reset(frame);
		break;
	case EFR:
		osmo_efr_sid_reset(frame);
		break;
	default:
		osmo_hr_sid_reset(frame);
	}
}

/* A perfect SID frame, built by C's own reset from the silence or homing frame. */
static void sid_frame(enum codec codec, uint8_t *frame)
{
	switch (codec) {
	case FR:
		memcpy(frame, osmo_gsm611_silence_frame, GSM_FR_BYTES);
		break;
	case EFR:
		memcpy(frame, osmo_gsm660_homing_frame, GSM_EFR_BYTES);
		break;
	default:
		memcpy(frame, osmo_gsm620_silence_frame, GSM_HR_BYTES);
	}
	reset(codec, frame);
	if (!check(codec, frame, frame_bytes[codec]))
		fail("reset frame is not a SID frame");
}

static void prbs_frame(uint8_t *frame, size_t len, unsigned int skip)
{
	struct osmo_prbs_state state;
	ubit_t bits[MAX_BITS];

	osmo_prbs_state_init(&state, &osmo_prbs15);
	/* Skip the first bits of the sequence, a buffer at a time. */
	while (skip) {
		unsigned int n = skip < MAX_BITS ? skip : MAX_BITS;

		osmo_prbs_get_ubits(bits, n, &state);
		skip -= n;
	}
	osmo_prbs_get_ubits(bits, len * 8, &state);
	osmo_ubit2pbit(frame, bits, len * 8);
}

static void frame_record(const char *name, const uint8_t *frame, size_t len)
{
	printf("{\"kind\":\"frame\",\"name\":\"%s\",\"bytes\":\"", name);
	hex(frame, len);
	printf("\"}\n");
}

static void frames(void)
{
	frame_record("osmo_gsm611_silence_frame", osmo_gsm611_silence_frame, GSM_FR_BYTES);
	frame_record("osmo_gsm620_silence_frame", osmo_gsm620_silence_frame, GSM_HR_BYTES);
	frame_record("osmo_gsm620_homing_frame", osmo_gsm620_homing_frame, GSM_HR_BYTES);
	frame_record("osmo_gsm660_homing_frame", osmo_gsm660_homing_frame, GSM_EFR_BYTES);
}

/* enum gsm610_rtp_bit_offsets, from the list the runner extracts from the header. */
static void bit_offsets(void)
{
	static const struct {
		const char *name;
		int value;
	} offsets[] = {
#define OFFSET(name) { #name, name },
#include GSM610_OFFSETS
#undef OFFSET
	};
	size_t i;

	printf("{\"kind\":\"fr_bit_offsets\",\"names\":\"");
	for (i = 0; i < ARRAY_SIZE(offsets); i++)
		printf(i ? " %s" : "%s", offsets[i].name);
	printf("\",\"values\":\"");
	for (i = 0; i < ARRAY_SIZE(offsets); i++)
		printf(i ? " %d" : "%d", offsets[i].value);
	printf("\"}\n");
}

/* Check, then classify without and with BCI. BCI and bfi_from_bci only apply to HR. */
static void classify_record(enum codec codec, const char *name, const uint8_t *frame)
{
	bool bfi = false;
	int class, class_bci = -1, bfi_out = -1;

	class = classify(codec, frame, false, NULL);
	if (codec == HR) {
		class_bci = classify(codec, frame, true, &bfi);
		bfi_out = bfi;
	}
	printf("{\"kind\":\"classify\",\"codec\":\"%s\",\"case\":\"%s\",\"frame\":\"",
	       codec_names[codec], name);
	hex(frame, frame_bytes[codec]);
	printf("\",\"check\":%d,\"class\":%d,\"class_bci\":%d,\"bfi\":%d}\n",
	       check(codec, frame, frame_bytes[codec]), class, class_bci, bfi_out);
}

static void find_sid_field(enum codec codec)
{
	uint8_t frame[MAX_BYTES];
	unsigned int bit;

	for (bit = 0; bit < frame_bytes[codec] * 8; bit++) {
		sid_frame(codec, frame);
		flip(frame, bit);
		/* Bits of the FR and EFR signature also fail the check. */
		if (codec != HR && bit < 4)
			continue;
		if (!check(codec, frame, frame_bytes[codec]))
			sid_field[codec][sid_field_len[codec]++] = bit;
	}
}

static void classifications(enum codec codec)
{
	uint8_t frame[MAX_BYTES];
	unsigned int bit, n, skip;
	size_t len = frame_bytes[codec];

	sid_frame(codec, frame);
	classify_record(codec, "sid", frame);
	/* Each bit flipped in turn. */
	for (bit = 0; bit < len * 8; bit++) {
		sid_frame(codec, frame);
		flip(frame, bit);
		classify_record(codec, "flip", frame);
	}
	/* The first n bits of the SID field flipped. */
	for (n = 2; n <= sid_field_len[codec]; n++) {
		sid_frame(codec, frame);
		for (bit = 0; bit < n; bit++)
			flip(frame, sid_field[codec][bit]);
		classify_record(codec, "deviations", frame);
	}
	/* The same with every bit outside the SID field flipped as well. */
	for (n = 0; n <= sid_field_len[codec]; n += (n < 20 ? 1 : 15)) {
		uint8_t outside[MAX_BYTES];

		sid_frame(codec, frame);
		memset(outside, 0xff, len);
		for (bit = 0; bit < sid_field_len[codec]; bit++)
			flip(outside, sid_field[codec][bit]);
		for (bit = 0; bit < len; bit++)
			frame[bit] ^= outside[bit];
		for (bit = 0; bit < n; bit++)
			flip(frame, sid_field[codec][bit]);
		classify_record(codec, "deviations_outside", frame);
	}
	for (skip = 0; skip < 8; skip++) {
		prbs_frame(frame, len, skip * 97);
		classify_record(codec, "prbs", frame);
	}
	memset(frame, 0, len);
	classify_record(codec, "zeros", frame);
	memset(frame, 0xff, len);
	classify_record(codec, "ones", frame);
	switch (codec) {
	case FR:
		classify_record(codec, "silence", osmo_gsm611_silence_frame);
		break;
	case EFR:
		classify_record(codec, "homing", osmo_gsm660_homing_frame);
		break;
	default:
		classify_record(codec, "silence", osmo_gsm620_silence_frame);
		classify_record(codec, "homing", osmo_gsm620_homing_frame);
	}
}

/* HR: zeros among class 1 and class 2 SID bits, in a frame reordered as voiced or, with
 * both mode bits 0, as unvoiced. Class 2 bits are the last 17 that channel coding takes. */
static void hr_thresholds(void)
{
	static const unsigned int class1_counts[] = { 0, 1, 2, 3, 4, 8, 9, 10, 11, 14, 15, 16,
						      20, 24, 25, 26, 40, 60 };
	static const unsigned int class2_counts[] = { 0, 1, 2, 5, 8, 17 };
	unsigned int class1[HR_BITS], class2[HR_BITS], n1, n2, i, j, k, voiced;

	for (voiced = 0; voiced < 2; voiced++) {
		const uint16_t *order = voiced ? gsm620_voiced_bitorder : gsm620_unvoiced_bitorder;

		n1 = n2 = 0;
		/* Where each SID field bit of a voiced SID frame lands. */
		for (i = 0; i < HR_BITS; i++) {
			unsigned int p = order[i];

			if (gsm620_voiced_bitorder[i] < 33 || p == 34 || p == 35)
				continue;
			if (i >= 95)
				class2[n2++] = p;
			else
				class1[n1++] = p;
		}
		for (i = 0; i < ARRAY_SIZE(class1_counts); i++) {
			for (j = 0; j < ARRAY_SIZE(class2_counts); j++) {
				uint8_t frame[GSM_HR_BYTES];

				if (class1_counts[i] > n1 || class2_counts[j] > n2)
					fail("threshold count out of range");
				memset(frame, 0xff, sizeof(frame));
				if (!voiced)
					frame[4] &= ~0x30;
				for (k = 0; k < class1_counts[i]; k++)
					flip(frame, class1[k]);
				for (k = 0; k < class2_counts[j]; k++)
					flip(frame, class2[k]);
				classify_record(HR, voiced ? "voiced" : "unvoiced", frame);
			}
		}
	}
}

/* HR's bfi_from_bci is only ever set to true: a NULL pointer, and an output already
 * true. */
static void hr_bfi_outputs(void)
{
	uint8_t frame[GSM_HR_BYTES];
	unsigned int bci, init, k, bit;

	for (k = 0; k < 3; k++) {
		memset(frame, 0xff, sizeof(frame));
		/* 0, 20 or 40 zeros in the SID field, after the mode bits. */
		for (bit = 0; bit < k * 20; bit++)
			flip(frame, 36 + bit);
		for (bci = 0; bci < 2; bci++) {
			for (init = 0; init < 3; init++) {
				bool bfi = init == 2;
				int class = osmo_hr_sid_classify(frame, bci, init ? &bfi : NULL);

				printf("{\"kind\":\"bfi\",\"frame\":\"");
				hex(frame, sizeof(frame));
				printf("\",\"bci\":%u,\"bfi_init\":%d,\"class\":%d,\"bfi\":%d}\n", bci,
				       init ? init == 2 : -1, class, init ? bfi : -1);
			}
		}
	}
}

static void check_record(enum codec codec, const char *name, const uint8_t *payload, size_t len)
{
	printf("{\"kind\":\"check\",\"codec\":\"%s\",\"case\":\"%s\",\"payload\":\"",
	       codec_names[codec], name);
	hex(payload, len);
	printf("\",\"len\":%zu,\"result\":%d}\n", len, check(codec, payload, len));
}

static void checks(enum codec codec)
{
	uint8_t payload[MAX_BYTES + GUARD];
	size_t len;
	unsigned int signature;

	/* A perfect SID frame, then each length up to one past the frame. */
	for (len = 0; len <= frame_bytes[codec] + 1; len++) {
		memset(payload, 0, sizeof(payload));
		sid_frame(codec, payload);
		check_record(codec, "length", payload, len);
	}
	if (codec == HR)
		return;
	for (signature = 0; signature < 16; signature++) {
		sid_frame(codec, payload);
		payload[0] = (signature << 4) | (payload[0] & 0x0f);
		check_record(codec, "signature", payload, frame_bytes[codec]);
	}
}

static void change_record(const char *kind, enum codec codec, const char *name,
			  const uint8_t *input, bool preen)
{
	uint8_t frame[MAX_BYTES + GUARD];
	size_t len = frame_bytes[codec];
	int rc = -1;

	memset(frame, FILL, sizeof(frame));
	memcpy(frame, input, len);
	if (!preen)
		reset(codec, frame);
	else if (codec == FR)
		rc = osmo_fr_sid_preen(frame);
	else
		rc = osmo_efr_sid_preen(frame);
	printf("{\"kind\":\"%s\",\"codec\":\"%s\",\"case\":\"%s\",\"input\":\"", kind,
	       codec_names[codec], name);
	hex(input, len);
	printf("\",\"rc\":%d,\"output\":\"", rc);
	hex(frame, len + GUARD);
	printf("\"}\n");
}

static void changes(enum codec codec, bool preen)
{
	const char *kind = preen ? "preen" : "reset";
	uint8_t frame[MAX_BYTES];
	size_t len = frame_bytes[codec];
	unsigned int skip, n;

	memset(frame, 0, len);
	change_record(kind, codec, "zeros", frame, preen);
	memset(frame, 0xff, len);
	change_record(kind, codec, "ones", frame, preen);
	for (skip = 0; skip < 4; skip++) {
		prbs_frame(frame, len, 1000 + skip * 97);
		change_record(kind, codec, "prbs", frame, preen);
	}
	/* A SID frame with 0 to 3 SID field errors and its other bits from the PRBS. */
	for (n = 0; n < 4; n++) {
		uint8_t sid[MAX_BYTES];
		unsigned int bit;

		sid_frame(codec, sid);
		prbs_frame(frame, len, 2000 + n * 97);
		for (bit = 0; bit < len * 8; bit++) {
			bool in_field = false;
			unsigned int i;

			for (i = 0; i < sid_field_len[codec]; i++)
				in_field |= sid_field[codec][i] == bit;
			if (in_field || (codec != HR && bit < 4))
				frame[bit / 8] = (frame[bit / 8] & ~(0x80 >> (bit % 8))) |
						 (sid[bit / 8] & (0x80 >> (bit % 8)));
		}
		for (bit = 0; bit < n; bit++)
			flip(frame, sid_field[codec][bit * 7]);
		change_record(kind, codec, "sid_errors", frame, preen);
	}
}

/* Upstream's codec_*_sid_test: parse each input line as upstream does, classify, and
 * compare with the next line of the .ok file. */
static void hr_to_ts101318(uint8_t *frame, const uint8_t *tidsp)
{
	ubit_t transmission[HR_BYTES_TIDSP * 8], codec_order[HR_BITS];
	const uint16_t *map;
	unsigned int i;

	osmo_pbit2ubit(transmission, tidsp, HR_BYTES_TIDSP * 8);
	/* The TI DSP format leaves 4 bits between the 95 class 1 and 17 class 2 bits. */
	memmove(transmission + 95, transmission + 95 + 4, 17);
	map = !transmission[93] && !transmission[94] ? gsm620_unvoiced_bitorder
						      : gsm620_voiced_bitorder;
	for (i = 0; i < HR_BITS; i++)
		codec_order[map[i]] = transmission[i];
	osmo_ubit2pbit(frame, codec_order, HR_BITS);
}

static void upstream_classify(enum codec codec, const char *in_path, const char *ok_path)
{
	FILE *in = fopen(in_path, "r"), *ok = fopen(ok_path, "r");
	char line[256], expected[256], printed[300];
	size_t len = frame_bytes[codec], digits = (codec == HR ? HR_BYTES_TIDSP : len) * 2;

	if (!in || !ok)
		fail("cannot open upstream test files");
	while (fgets(line, sizeof(line), in)) {
		char *cp = line, *hex_str;
		uint8_t input[HR_BYTES_TIDSP], frame[MAX_BYTES];
		bool bci = false, bfi = false;
		int class;
		size_t i;

		while (isspace((unsigned char)*cp))
			cp++;
		if (*cp == '\0' || *cp == '#')
			continue;
		hex_str = cp;
		for (i = 0; i < digits; i++, cp++)
			if (!isxdigit((unsigned char)*cp))
				fail("invalid upstream input");
		if (*cp)
			*cp++ = '\0';
		if (codec == HR) {
			while (isspace((unsigned char)*cp))
				cp++;
			if (*cp != '0' && *cp != '1')
				fail("invalid upstream BCI flag");
			bci = *cp == '1';
		}
		if (osmo_hexparse(hex_str, input, digits / 2) != (int)(digits / 2))
			fail("invalid upstream hex");
		if (codec == HR)
			hr_to_ts101318(frame, input);
		else
			memcpy(frame, input, len);
		class = classify(codec, frame, bci, &bfi);
		if (codec == HR)
			snprintf(printed, sizeof(printed), "%s %d ==> %d %d\n", hex_str, bci, class,
				 bfi);
		else
			snprintf(printed, sizeof(printed), "%s ==> %d\n", hex_str, class);
		if (!fgets(expected, sizeof(expected), ok) || strcmp(printed, expected))
			fail("result differs from upstream's .ok file");
		classify_record(codec, "upstream", frame);
	}
	if (fgets(expected, sizeof(expected), ok))
		fail("upstream's .ok file has more results");
	fclose(in);
	fclose(ok);
}

/* codec_test's FR and HR SID checks: each "FR SID ? ..." and "FR SID ...:" line holds the
 * payload and C's result. */
static void upstream_checks(const char *ok_path)
{
	FILE *ok = fopen(ok_path, "r");
	char line[512];
	unsigned int count = 0;

	if (!ok)
		fail("cannot open codec_test.ok");
	while (fgets(line, sizeof(line), ok)) {
		enum codec codec;
		uint8_t payload[MAX_BYTES];
		char *cp, *end;
		size_t len = 0;
		int expected;

		if (!strncmp(line, "FR SID ", 7))
			codec = FR;
		else if (!strncmp(line, "HR SID ", 7))
			codec = HR;
		else
			continue;
		cp = line + 7;
		if (*cp == '?')
			cp += 2;
		end = strrchr(line, ':');
		if (!end)
			fail("invalid codec_test.ok SID line");
		expected = atoi(end + 1);
		while (cp < end && len < sizeof(payload)) {
			unsigned int byte;

			if (sscanf(cp, "%2x", &byte) != 1)
				break;
			payload[len++] = byte;
			cp += 3;
		}
		if (len != frame_bytes[codec] || check(codec, payload, len) != expected)
			fail("SID check differs from codec_test.ok");
		check_record(codec, "upstream", payload, len);
		count++;
	}
	if (count != 20)
		fail("expected 20 SID checks in codec_test.ok");
	fclose(ok);
}

int main(int argc, char **argv)
{
	enum codec codec;

	if (argc != 8)
		fail("usage: sid_vector FR.in FR.ok EFR.in EFR.ok HR.in HR.ok codec_test.ok");
	printf("{\"schema\":\"codec-sid-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	frames();
	bit_offsets();
	for (codec = FR; codec <= HR; codec++)
		find_sid_field(codec);
	if (sid_field_len[FR] != 95 || sid_field_len[EFR] != 95 || sid_field_len[HR] != 79)
		fail("unexpected SID field size");
	for (codec = FR; codec <= HR; codec++)
		classifications(codec);
	hr_thresholds();
	hr_bfi_outputs();
	upstream_classify(FR, argv[1], argv[2]);
	upstream_classify(EFR, argv[3], argv[4]);
	upstream_classify(HR, argv[5], argv[6]);
	for (codec = FR; codec <= HR; codec++)
		checks(codec);
	upstream_checks(argv[7]);
	for (codec = FR; codec <= HR; codec++)
		changes(codec, false);
	changes(FR, true);
	changes(EFR, true);
	return 0;
}
