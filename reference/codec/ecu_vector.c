/*
 * Reference harness for libosmocodec's error concealment unit (ECU) API (ecu.c) and
 * its full rate implementation (ecu_fr.c).
 *
 * Calls the public API directly and writes NDJSON: a metadata line, one record per
 * codec osmo_ecu_init() is asked for, then sequences. Each sequence starts a new ECU
 * and records every osmo_ecu_frame_in() and osmo_ecu_frame_out() call in order, with
 * osmo_ecu_is_dtx_pause() after it. Output frames start in a buffer filled with FILL
 * and are recorded with GUARD bytes past the frame.
 *
 * It replays the ECU sequences of upstream's codec_ecu_fr_test from its .ok file, and
 * exits with an error unless every output matches that file.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <osmocom/codec/codec.h>
#include <osmocom/codec/ecu.h>
#include <osmocom/core/bits.h>
#include <osmocom/core/prbs.h>
#include <osmocom/core/utils.h>

#define COMMIT "d2886bf3e648284ec798947b87f70022cf64d643"
#define GUARD 4
#define FILL 0xa5

static struct osmo_ecu_state *ecu;

static void fail(const char *what)
{
	fprintf(stderr, "ecu_vector: %s\n", what);
	exit(1);
}

static void hex(const uint8_t *bytes, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++)
		printf("%02x", bytes[i]);
}

static void init(int codec)
{
	struct osmo_ecu_state *state = osmo_ecu_init(NULL, codec);

	printf("{\"kind\":\"init\",\"codec\":%d,\"created\":%d}\n", codec, state != NULL);
	if (state)
		osmo_ecu_destroy(state);
}

static void sequence(const char *name)
{
	if (ecu)
		osmo_ecu_destroy(ecu);
	ecu = osmo_ecu_init(NULL, OSMO_ECU_CODEC_FR);
	if (!ecu)
		fail("no FR ECU");
	printf("{\"kind\":\"sequence\",\"case\":\"%s\",\"dtx\":%d}\n", name,
	       osmo_ecu_is_dtx_pause(ecu));
}

static void input(bool bfi, const uint8_t *frame, size_t len)
{
	int rc = osmo_ecu_frame_in(ecu, bfi, frame, len);

	printf("{\"kind\":\"in\",\"bfi\":%d,\"frame\":\"", bfi);
	hex(frame, len);
	printf("\",\"rc\":%d,\"dtx\":%d}\n", rc, osmo_ecu_is_dtx_pause(ecu));
}

static void good(const uint8_t *frame)
{
	input(false, frame, GSM_FR_BYTES);
}

static void output(uint8_t *frame)
{
	uint8_t buffer[GSM_FR_BYTES + GUARD];
	int rc;

	memset(buffer, FILL, sizeof(buffer));
	rc = osmo_ecu_frame_out(ecu, buffer);
	printf("{\"kind\":\"out\",\"rc\":%d,\"frame\":\"", rc);
	hex(buffer, sizeof(buffer));
	printf("\",\"dtx\":%d}\n", osmo_ecu_is_dtx_pause(ecu));
	if (frame)
		memcpy(frame, buffer, GSM_FR_BYTES);
}

static void lose(unsigned int count)
{
	while (count--)
		output(NULL);
}

static void set_xmaxc(uint8_t *frame, unsigned int sub, uint8_t xmaxc)
{
	ubit_t bits[GSM_FR_BYTES * 8];
	unsigned int i;

	osmo_pbit2ubit(bits, frame, sizeof(bits));
	for (i = 0; i < 6; i++)
		bits[51 + 56 * sub + i] = (xmaxc >> (5 - i)) & 1;
	osmo_ubit2pbit(frame, bits, sizeof(bits));
}

/* A speech frame: number `index` of PRBS15 cut into frames, with the signature and the
 * given block amplitudes. */
static void speech(uint8_t *frame, unsigned int index, uint8_t x0, uint8_t x1, uint8_t x2,
		   uint8_t x3)
{
	struct osmo_prbs_state state;
	ubit_t bits[GSM_FR_BYTES * 8];

	osmo_prbs_state_init(&state, &osmo_prbs15);
	do {
		osmo_prbs_get_ubits(bits, sizeof(bits), &state);
	} while (index--);
	osmo_ubit2pbit(frame, bits, sizeof(bits));
	frame[0] = 0xd0 | (frame[0] & 0x0f);
	set_xmaxc(frame, 0, x0);
	set_xmaxc(frame, 1, x1);
	set_xmaxc(frame, 2, x2);
	set_xmaxc(frame, 3, x3);
	if (osmo_fr_sid_classify(frame) != OSMO_GSM631_SID_CLASS_SPEECH)
		fail("not a speech frame");
}

/* A perfect SID frame with the LARc of speech frame `index`. */
static void sid(uint8_t *frame, unsigned int index, uint8_t xmaxc)
{
	speech(frame, index, xmaxc, xmaxc, xmaxc, xmaxc);
	osmo_fr_sid_reset(frame);
	if (!osmo_fr_check_sid(frame, GSM_FR_BYTES))
		fail("not a SID frame");
}

/* An invalid SID frame: eight bits of the SID field set, the most significant bits of
 * the first subframe's first pulses. */
static void invalid_sid(uint8_t *frame, unsigned int index, uint8_t xmaxc)
{
	unsigned int i;

	sid(frame, index, xmaxc);
	for (i = 0; i < 8; i++)
		frame[(57 + 3 * i) / 8] |= 0x80 >> ((57 + 3 * i) % 8);
	if (osmo_fr_sid_classify(frame) != OSMO_GSM631_SID_CLASS_INVALID)
		fail("not an invalid SID frame");
}

static void speech_sequences(void)
{
	static const uint8_t levels[][4] = {
		{ 63, 63, 63, 63 }, { 0, 4, 5, 63 }, { 33, 8, 1, 9 }, { 5, 5, 5, 5 },
		{ 4, 4, 4, 4 }, { 0, 0, 0, 0 },
	};
	uint8_t frame[GSM_FR_BYTES];
	unsigned int i;

	sequence("no_input");
	lose(2);

	for (i = 0; i < ARRAY_SIZE(levels); i++) {
		sequence("speech_loss");
		speech(frame, i, levels[i][0], levels[i][1], levels[i][2], levels[i][3]);
		good(frame);
		lose(20);
	}

	/* The grid positions carry on from one loss to the next. */
	sequence("speech_recovery");
	speech(frame, 6, 40, 41, 42, 43);
	good(frame);
	lose(3);
	speech(frame, 7, 20, 30, 10, 12);
	good(frame);
	lose(12);
	speech(frame, 8, 50, 51, 52, 53);
	good(frame);
	speech(frame, 9, 30, 31, 32, 33);
	good(frame);
	lose(2);
}

static void sid_sequences(void)
{
	static const uint8_t levels[] = { 63, 9, 8, 5, 4, 0 };
	uint8_t frame[GSM_FR_BYTES];
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(levels); i++) {
		sequence("sid_loss");
		sid(frame, 10 + i, levels[i]);
		good(frame);
		lose(levels[i] == 63 ? 68 : 52);
	}

	/* One wrong SID field bit, other unused bits set, and unequal block amplitudes. */
	sequence("sid_repair");
	sid(frame, 16, 12);
	set_xmaxc(frame, 0, 60);
	set_xmaxc(frame, 1, 50);
	set_xmaxc(frame, 2, 40);
	set_xmaxc(frame, 3, 31);
	frame[57 / 8] |= 0x80 >> (57 % 8);
	frame[5] = 0xff;
	frame[6] |= 0xe0;
	if (osmo_fr_sid_classify(frame) != OSMO_GSM631_SID_CLASS_VALID)
		fail("not a valid SID frame");
	good(frame);
	lose(2);

	sequence("sid_updates");
	sid(frame, 17, 30);
	good(frame);
	lose(47);
	sid(frame, 18, 20);
	good(frame);
	lose(50);
	sid(frame, 19, 25);
	good(frame);
	lose(48);

	sequence("speech_pause_speech");
	speech(frame, 20, 34, 35, 36, 37);
	good(frame);
	lose(2);
	sid(frame, 21, 14);
	good(frame);
	lose(23);
	sid(frame, 22, 16);
	good(frame);
	lose(3);
	speech(frame, 23, 22, 23, 24, 25);
	good(frame);
	lose(8);
}

/* Invalid SID frames. C resets its lost SID count and changes nothing else. */
static void invalid_sid_sequences(void)
{
	uint8_t frame[GSM_FR_BYTES];

	/* During comfort noise the count restarts. */
	sequence("invalid_sid_in_pause");
	sid(frame, 24, 28);
	good(frame);
	lose(40);
	invalid_sid(frame, 25, 60);
	good(frame);
	lose(56);

	/* With nothing to substitute. */
	sequence("invalid_sid_first");
	invalid_sid(frame, 26, 28);
	good(frame);
	lose(2);

	/* Once muting has begun, and once it has finished. */
	sequence("invalid_sid_in_muting");
	sid(frame, 27, 28);
	good(frame);
	lose(50);
	invalid_sid(frame, 28, 60);
	good(frame);
	lose(56);

	sequence("invalid_sid_after_muting");
	sid(frame, 29, 12);
	good(frame);
	lose(52);
	invalid_sid(frame, 30, 60);
	good(frame);
	lose(52);

	/* At the end of a speech burst, with and without an earlier SID frame. */
	sequence("invalid_sid_after_speech");
	speech(frame, 31, 34, 35, 36, 37);
	good(frame);
	invalid_sid(frame, 32, 60);
	good(frame);
	lose(58);

	sequence("invalid_sid_after_lost_speech");
	speech(frame, 33, 34, 35, 36, 37);
	good(frame);
	lose(3);
	invalid_sid(frame, 34, 60);
	good(frame);
	lose(10);

	sequence("invalid_sid_after_second_burst");
	sid(frame, 35, 18);
	good(frame);
	lose(5);
	speech(frame, 36, 40, 41, 42, 43);
	good(frame);
	invalid_sid(frame, 37, 60);
	good(frame);
	lose(14);
}

/* Input frame_in() ignores: bad frames, other lengths and signatures. */
static void ignored_input(void)
{
	uint8_t saved[GSM_FR_BYTES], frame[GSM_FR_BYTES + 1] = { 0 };
	unsigned int signature;

	sequence("ignored");
	speech(saved, 38, 44, 45, 46, 47);
	good(saved);
	speech(frame, 39, 10, 11, 12, 13);
	input(true, frame, GSM_FR_BYTES);
	input(true, frame, 0);
	input(false, frame, 0);
	input(false, frame, GSM_FR_BYTES - 1);
	input(false, frame, GSM_FR_BYTES + 1);
	sid(frame, 40, 10);
	input(true, frame, GSM_FR_BYTES);
	for (signature = 0; signature < 16; signature++) {
		if (signature == 0xd)
			continue;
		frame[0] = signature << 4 | (frame[0] & 0x0f);
		good(frame);
	}
	lose(2);
	/* Ignored input doesn't restart muting or end a pause either. */
	input(true, saved, GSM_FR_BYTES);
	lose(1);
	sid(frame, 41, 10);
	good(frame);
	lose(46);
	input(true, frame, GSM_FR_BYTES);
	input(true, saved, GSM_FR_BYTES);
	lose(4);
}

/* Reads the hex frame after `prefix`; false when the line doesn't start with it. */
static bool ok_frame(const char *line, const char *prefix, uint8_t *frame)
{
	char text[GSM_FR_BYTES * 2 + 1];
	size_t skip = strlen(prefix);

	if (strncmp(line, prefix, skip))
		return false;
	if (strlen(line) < skip + sizeof(text) - 1)
		fail("short frame in codec_ecu_fr_test.ok");
	memcpy(text, line + skip, sizeof(text) - 1);
	text[sizeof(text) - 1] = '\0';
	if (osmo_hexparse(text, frame, GSM_FR_BYTES) != GSM_FR_BYTES)
		fail("bad frame in codec_ecu_fr_test.ok");
	return true;
}

/* The two sequences codec_ecu_fr_test runs through the ECU API. Its other two use the
 * deprecated osmo_ecu_fr_reset() and osmo_ecu_fr_conceal(). */
static void upstream(const char *path)
{
	FILE *file = fopen(path, "r");
	uint8_t frame[GSM_FR_BYTES], expected[GSM_FR_BYTES], zero[1] = { 0 };
	bool active = false, lost = false;
	unsigned int outputs = 0;
	char line[512];

	if (!file)
		fail("can't open codec_ecu_fr_test.ok");
	while (fgets(line, sizeof(line), file)) {
		if (!strncmp(line, "=>", 2)) {
			active = strstr(line, "using ECU abstraction") != NULL;
			if (active)
				sequence(strstr(line, "realistic") ? "upstream_realistic"
								   : "upstream_simple");
			continue;
		}
		if (!active)
			continue;
		if (ok_frame(line, "Start with: ", frame)) {
			good(frame);
		} else if (!strncmp(line, "conceal: ", 9)) {
			output(frame);
			if (!ok_frame(line + 13, "result: ", expected))
				fail("unexpected line in codec_ecu_fr_test.ok");
			if (memcmp(frame, expected, GSM_FR_BYTES))
				fail("output differs from codec_ecu_fr_test.ok");
			outputs++;
		} else if (!strncmp(line, " * input:  (bad)", 16)) {
			input(true, zero, 0);
			lost = true;
		} else if (ok_frame(line, " * input:  ", frame)) {
			good(frame);
			lost = false;
		} else if (lost && ok_frame(line, " * output: ", expected)) {
			output(frame);
			if (memcmp(frame, expected, GSM_FR_BYTES))
				fail("output differs from codec_ecu_fr_test.ok");
			outputs++;
		}
	}
	fclose(file);
	if (outputs != 50)
		fail("codec_ecu_fr_test.ok doesn't hold its 50 ECU outputs");
}

int main(int argc, char **argv)
{
	int codec;

	if (argc != 2)
		fail("usage: ecu-vector codec_ecu_fr_test.ok");
	printf("{\"schema\":\"codec-ecu-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	for (codec = OSMO_ECU_CODEC_HR; codec <= _NUM_OSMO_ECU_CODECS; codec++)
		init(codec);
	speech_sequences();
	sid_sequences();
	invalid_sid_sequences();
	ignored_input();
	upstream(argv[1]);
	osmo_ecu_destroy(ecu);
	return 0;
}
