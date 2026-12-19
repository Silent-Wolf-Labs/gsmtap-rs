/*
 * Reference harness for libosmogsm's support of location services in BSSMAP (3GPP TS 48.008):
 * the builders of the PERFORM LOCATION messages, the encoder and decoder of the Location Type
 * and LCS Cause (3GPP TS 49.031), and geographical area descriptions (3GPP TS 23.032).
 *
 * Calls the API directly and writes NDJSON: a metadata line, then one section per function.
 * Builders and the two elements' encoders are recorded as in group_call_vector.c. The other
 * functions have their arguments, then what they returned and wrote. Coordinates are in
 * micro-degrees, uncertainties in millimeters.
 *
 * The decoders of the Location Type and LCS Cause have what they wrote also when they fail.
 *
 * Upstream's gad_test has one area, which is recorded here with the result its .ok file has.
 *
 * There is no record of osmo_gad_raw_to_str_buf(), osmo_gad_raw_to_str_c() or
 * gsm0808_enc_lcs_cause(), which libosmogsm doesn't export.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#define _GNU_SOURCE
#include <talloc.h>

#include <osmocom/gsm/bssmap_le.h>
#include <osmocom/gsm/gad.h>
#include <osmocom/gsm/gsm0808_lcs.h>

/* This harness has no arguments of these kinds. */
#pragma GCC diagnostic ignored "-Wunused-function"
#include "message_records.h"

static void signed_arg(const char *key, int64_t value)
{
	printf(",\"%s\":\"%lld\"", key, (long long)value);
}

static void optional_octet(const char *key, bool present, uint8_t octet)
{
	hex_arg(key, present ? &octet : NULL, 1);
}

/* ---- Coordinates and uncertainties ---- */

static void coordinate_enc(bool lat, int32_t deg)
{
	start(lat ? "lat_enc" : "lon_enc");
	signed_arg("deg", deg);
	number_arg("code", lat ? osmo_gad_enc_lat(deg) : osmo_gad_enc_lon(deg));
	finish(NULL);
}

static void coordinate_dec(bool lat, uint32_t code)
{
	start(lat ? "lat_dec" : "lon_dec");
	number_arg("code", code);
	signed_arg("deg", lat ? osmo_gad_dec_lat(code) : osmo_gad_dec_lon(code));
	finish(NULL);
}

static void sweep_coordinate(bool lat)
{
	const int32_t max = lat ? 90000000 : 180000000;

	for (int32_t deg = -24; deg <= 24; deg++)
		coordinate_enc(lat, deg);
	for (int32_t deg = 0; deg <= 24; deg++) {
		coordinate_enc(lat, max - deg);
		coordinate_enc(lat, deg - max);
	}
	for (int32_t deg = -max; deg < max; deg += lat ? 1234567 : 2345678)
		coordinate_enc(lat, deg);
	/* Out of range, which C's documentation has no result for. */
	coordinate_enc(lat, max + 1);
	coordinate_enc(lat, -max - 1);
	coordinate_enc(lat, INT32_MAX);
	coordinate_enc(lat, INT32_MIN);
	coordinate_enc(lat, lat ? 23000006 : 42000002);

	for (uint32_t i = 0; i <= 16; i++) {
		coordinate_dec(lat, i);
		coordinate_dec(lat, 0x7fffff - i);
		coordinate_dec(lat, 0x800000 + i);
		coordinate_dec(lat, 0xffffff - i);
	}
	for (uint32_t code = 0; code <= 0xffffff; code += 65521)
		coordinate_dec(lat, code);
	coordinate_dec(lat, lat ? 0x20b60c : 0x1dddde);
}

static void unc_enc(uint32_t mm)
{
	start("unc_enc");
	number_arg("mm", mm);
	number_arg("code", osmo_gad_enc_unc(mm));
	finish(NULL);
}

static void sweep_unc(void)
{
	for (unsigned code = 0; code <= 127; code++) {
		const uint32_t mm = osmo_gad_dec_unc(code);

		if (mm)
			unc_enc(mm - 1);
		unc_enc(mm);
		unc_enc(mm + 1);
	}
	unc_enc(18000000);
	unc_enc(UINT32_MAX);
	for (unsigned code = 0; code <= 0xff; code++) {
		start("unc_dec");
		number_arg("code", code);
		number_arg("mm", osmo_gad_dec_unc(code));
		finish(NULL);
	}
}

/* ---- Areas ---- */

/* Octets of an area, followed by zeros. */
static union gad_raw raw_area(uint8_t first, size_t len)
{
	union gad_raw raw = {};

	memcpy((uint8_t *)&raw + 1, pattern, len - 1);
	*(uint8_t *)&raw = first;
	return raw;
}

static void error_args(const struct osmo_gad_err *err)
{
	if (!err) {
		text_arg("error_type", "-");
		text_arg("log", "-");
		return;
	}
	signed_arg("error_type", (int)err->type);
	text_arg("log", err->logmsg);
}

static void gad_read(uint8_t first, size_t len)
{
	uint8_t *data = malloc(len ? len : 1);
	union gad_raw raw, untouched;
	struct osmo_gad_err *err;
	void *ctx = talloc_named_const(NULL, 0, "read");
	int rc;

	if (len) {
		const union gad_raw area = raw_area(first, sizeof(area));
		memcpy(data, &area, len);
	}
	memset(&raw, 0xa5, sizeof(raw));
	untouched = raw;
	start("gad_read");
	hex_arg("in", data, len);
	rc = osmo_gad_raw_read(&raw, &err, ctx, data, len);
	signed_arg("rc", rc);
	if (rc)
		CHECK(err && err->rc == rc && !memcmp(&raw, &untouched, sizeof(raw)));
	else
		CHECK(!err && !memcmp(&raw, data, len));
	error_args(err);
	finish(NULL);
	talloc_free(ctx);
	free(data);
}

static void gad_write(uint8_t first)
{
	const union gad_raw raw = raw_area(first, sizeof(raw));
	struct msgb *msg = msgb_alloc(128, "area");

	start("gad_write");
	hex_arg("raw", &raw, sizeof(raw));
	signed_arg("rc", osmo_gad_raw_write(msg, &raw));
	finish(msg);
}

static struct osmo_gad circle(int32_t lat, int32_t lon, uint32_t unc)
{
	return (struct osmo_gad){
		.type = GAD_TYPE_ELL_POINT_UNC_CIRCLE,
		.ell_point_unc_circle = { .lat = lat, .lon = lon, .unc = unc },
	};
}

/* The first members of every shape are a latitude and a longitude. */
static void area_args(const struct osmo_gad *gad)
{
	number_arg("type", gad->type);
	signed_arg("lat", gad->ell_point_unc_circle.lat);
	signed_arg("lon", gad->ell_point_unc_circle.lon);
	number_arg("unc", gad->ell_point_unc_circle.unc);
}

static void gad_enc(const struct osmo_gad *gad)
{
	union gad_raw raw;
	int rc;

	start("gad_enc");
	area_args(gad);
	rc = osmo_gad_enc(&raw, gad);
	signed_arg("rc", rc);
	hex_arg("raw", rc < 0 ? NULL : &raw, rc);
	finish(NULL);
}

static void gad_dec(const uint8_t *octets)
{
	union gad_raw raw = {};
	struct osmo_gad gad;
	struct osmo_gad_err *err = NULL;
	void *ctx = talloc_named_const(NULL, 0, "dec");
	int rc;

	memcpy(&raw, octets, 8);
	start("gad_dec");
	hex_arg("raw", octets, 8);
	rc = osmo_gad_dec(&gad, &err, ctx, &raw);
	signed_arg("rc", rc);
	CHECK(!rc == !err);
	area_args(&gad);
	error_args(err);
	finish(NULL);
	talloc_free(ctx);
}

static void gad_text(const struct osmo_gad *gad)
{
	char text[256];

	start("gad_text");
	area_args(gad);
	CHECK(osmo_gad_to_str_buf(text, sizeof(text), gad) == (int)strlen(text));
	text_arg("text", text);
	finish(NULL);
}

static const struct { int32_t lat, lon; uint32_t unc; } circles[] = {
	{ 23000006, 42000002, 442592 }, { 0, 0, 0 }, { 1, 1, 999 }, { -1, -1, 1000 },
	{ 90000000, 180000000, 18000000 }, { -90000000, -180000000, 1806627477 },
	{ 89999990, 179999990, UINT32_MAX }, { -52518611, 13408333, 57300 },
	{ 90000001, 0, 0 }, { -90000001, 0, 0 }, { 0, 180000001, 0 }, { 0, -180000001, 0 },
	{ 10000000, -500000, 10 },
};

static void sweep_gad(void)
{
	static const uint8_t lengths[16] = { 7, 8, 0, 11, 0, 0, 0, 0, 9, 14, 13, 13, 18, 13, 18 };
	uint8_t octets[8] = { 0x10, 0x20, 0xb6, 0x0c, 0x1d, 0xdd, 0xde, 0x28 };

	gad_read(0, 0);
	for (unsigned type = 0; type <= 15; type++)
		for (unsigned len = 1; len <= 20; len++)
			gad_read(type << 4, len);
	for (unsigned points = 0; points <= 15; points++)
		for (unsigned more = 0; more <= 2; more++)
			gad_read(0x50 | points, points * 6 + more);
	for (unsigned type = 0; type <= 15; type++)
		if (lengths[type])
			gad_read(type << 4 | 0xf, lengths[type]);
	for (unsigned first = 0; first <= 0xff; first++)
		gad_write(first);

	for (size_t i = 0; i < ARRAY_SIZE(circles); i++) {
		struct osmo_gad gad = circle(circles[i].lat, circles[i].lon, circles[i].unc);
		gad_enc(&gad);
	}
	for (unsigned type = 0; type <= 15; type++) {
		struct osmo_gad gad = circle(1000000, 2000000, 0);
		gad.type = type;
		gad_enc(&gad);
	}

	gad_dec(octets);
	for (unsigned unc = 0; unc <= 0xff; unc++) {
		octets[7] = unc;
		gad_dec(octets);
	}
	octets[7] = 0x28;
	for (unsigned first = 0; first <= 0xff; first++) {
		octets[0] = first;
		gad_dec(octets);
	}

	for (unsigned type = 0; type <= 16; type++) {
		start("gad_name");
		number_arg("type", type);
		text_arg("text", osmo_gad_type_name(type));
		finish(NULL);
	}
	for (size_t i = 0; i < ARRAY_SIZE(circles); i++) {
		struct osmo_gad gad = circle(circles[i].lat, circles[i].lon, circles[i].unc);
		gad_text(&gad);
		gad.type = GAD_TYPE_ELL_POINT;
		gad_text(&gad);
	}
	for (unsigned type = 2; type <= 16; type++) {
		struct osmo_gad gad = circle(1000000, 2000000, 0);
		gad.type = type;
		gad_text(&gad);
	}
}

/* ---- Elements ---- */

static void location_type_encode(unsigned info, unsigned method)
{
	const struct bssmap_le_location_type lt = {
		.location_information = info, .positioning_method = method,
	};
	struct msgb *msg = msgb_alloc(64, "element");

	start("location_type_encode");
	number_arg("info", info);
	number_arg("method", method);
	signed_arg("rc", osmo_bssmap_le_ie_enc_location_type(msg, &lt));
	finish(msg);
}

static void location_type_dec(const uint8_t *value, size_t len)
{
	struct bssmap_le_location_type lt;
	int rc;

	memset(&lt, 0xa5, sizeof(lt));
	start("location_type_dec");
	hex_arg("in", value, len);
	rc = osmo_bssmap_le_ie_dec_location_type(&lt, -1, -1, NULL, NULL, value, len);
	signed_arg("rc", rc);
	number_arg("info", lt.location_information);
	number_arg("method", lt.positioning_method);
	finish(NULL);
}

static void cause_args(const struct lcs_cause_ie *cause)
{
	number_arg("cause", cause->cause_val);
	optional_octet("diagnostic", cause->diag_val_present, cause->diag_val);
}

static void lcs_cause_encode(const struct lcs_cause_ie *cause)
{
	struct msgb *msg = msgb_alloc(64, "element");

	start("lcs_cause_encode");
	cause_args(cause);
	signed_arg("rc", osmo_lcs_cause_enc(msg, cause));
	finish(msg);
}

static void lcs_cause_dec(const uint8_t *value, size_t len)
{
	struct lcs_cause_ie cause;
	int rc;

	memset(&cause, 0, sizeof(cause));
	start("lcs_cause_dec");
	hex_arg("in", value, len);
	rc = osmo_lcs_cause_dec(&cause, -1, -1, NULL, NULL, value, len);
	signed_arg("rc", rc);
	number_arg("present", cause.present);
	cause_args(&cause);
	finish(NULL);
}

static void sweep_elements(void)
{
	for (unsigned info = 0; info <= 4; info++)
		for (unsigned method = 0; method <= 7; method++)
			location_type_encode(info, method);
	location_type_dec(pattern, 0);
	for (unsigned info = 0; info <= 0xff; info++)
		for (unsigned len = 1; len <= 3; len++) {
			const uint8_t value[] = { info, 3, 0x55 };
			location_type_dec(value, len);
		}
	for (unsigned info = 0; info <= 2; info++)
		for (unsigned method = 0; method <= 0xff; method++) {
			const uint8_t value[] = { info, method };
			location_type_dec(value, 2);
		}

	for (unsigned octet = 0; octet <= 0xff; octet++)
		for (unsigned present = 0; present <= 1; present++) {
			const struct lcs_cause_ie cause = {
				.present = true, .cause_val = octet, .diag_val_present = present, .diag_val = 7,
			};
			lcs_cause_encode(&cause);
		}
	lcs_cause_dec(pattern, 0);
	for (unsigned octet = 0; octet <= 0xff; octet++)
		for (unsigned len = 1; len <= 4; len++) {
			const uint8_t value[] = { octet, 7, 0x55, 0x66 };
			lcs_cause_dec(value, len);
		}
}

/* ---- Messages ---- */

static void location_request(unsigned info, unsigned method, uint8_t type, const char *digits)
{
	struct gsm0808_perform_location_request params = {
		.location_type = { .location_information = info, .positioning_method = method },
		.imsi = { .type = type },
	};

	CHECK(strlen(digits) < sizeof(params.imsi.imeisv));
	strcpy(params.imsi.imeisv, digits);
	start("location_request");
	number_arg("info", info);
	number_arg("method", method);
	printf(",\"mi\":\"%u.%s\"", type, digits);
	finish(gsm0808_create_perform_location_request(&params));
}

static void location_response(int first, const struct lcs_cause_ie *cause)
{
	struct gsm0808_perform_location_response params = {
		.location_estimate_present = first >= 0, .lcs_cause = *cause,
	};

	if (first >= 0)
		params.location_estimate = raw_area(first, sizeof(params.location_estimate));
	start("location_response");
	hex_arg("estimate", first >= 0 ? &params.location_estimate : NULL, sizeof(params.location_estimate));
	number_arg("present", cause->present);
	cause_args(cause);
	finish(gsm0808_create_perform_location_response(&params));
}

static void sweep_messages(void)
{
	static const struct { uint8_t type; const char *digits; } identities[] = {
		{ GSM_MI_TYPE_NONE, "" }, { GSM_MI_TYPE_IMSI, "001010123456789" },
		{ GSM_MI_TYPE_IMSI, "00101012345678" }, { GSM_MI_TYPE_IMSI, "001010" },
		{ GSM_MI_TYPE_IMSI, "00101" }, { GSM_MI_TYPE_IMSI, "" }, { GSM_MI_TYPE_IMSI, "00101012345678a" },
		{ GSM_MI_TYPE_IMEI, "35209900176148" }, { GSM_MI_TYPE_IMEISV, "3520990017614823" },
	};
	struct lcs_cause_ie cause = {};

	for (size_t i = 0; i < ARRAY_SIZE(identities); i++)
		for (unsigned info = 0; info <= 3; info++)
			for (unsigned method = 0; method <= 5; method++)
				location_request(info, method, identities[i].type, identities[i].digits);
	for (int first = -1; first <= 0xff; first++)
		location_response(first, &cause);
	for (int first = -1; first <= 0x10; first += 0x11)
		for (unsigned octet = 0; octet <= 0xff; octet++)
			for (unsigned present = 0; present <= 1; present++) {
				cause = (struct lcs_cause_ie){
					.present = true, .cause_val = octet,
					.diag_val_present = present, .diag_val = 7,
				};
				location_response(first, &cause);
			}
	for (unsigned octet = 0; octet <= 0xff; octet++)
		for (unsigned present = 0; present <= 1; present++) {
			cause = (struct lcs_cause_ie){
				.present = true, .cause_val = octet, .diag_val_present = present, .diag_val = 7,
			};
			start("location_abort");
			cause_args(&cause);
			finish(gsm0808_create_perform_location_abort(&cause));
		}
}

int main(void)
{
	static const uint8_t upstream[] = { 0x10, 0x20, 0xb6, 0x0c, 0x1d, 0xdd, 0xde, 0x28 };
	const struct osmo_gad gad = circle(circles[0].lat, circles[0].lon, circles[0].unc);
	union gad_raw raw;

	fill_pattern();
	CHECK(osmo_gad_enc(&raw, &gad) == 8 && !memcmp(&raw, upstream, 8));
	printf("{\"schema\":\"gsm0808_location-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	for (int i = 0; i < 2; i++)
		sweep_coordinate(!i);
	sweep_unc();
	sweep_gad();
	sweep_elements();
	sweep_messages();
	return EXIT_SUCCESS;
}
