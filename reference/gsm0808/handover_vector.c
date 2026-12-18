/*
 * Reference harness for libosmogsm's builders of the BSSMAP handover messages (3GPP TS
 * 48.008 3.2.1): required, required reject, request and its acknowledge, command, detect,
 * succeeded, complete, failure and performed.
 *
 * Calls the API directly and writes NDJSON: a metadata line, then one section per builder.
 * Records are as in message_vector.c: the arguments as strings, "-" for one that's absent,
 * then the message or "-" where C returns NULL. A cell identifier, channel type and the
 * encryption information are the value of the element C's own encoder makes of them.
 *
 * The Old BSS to New BSS Information is four arguments: "info" is 1 if the struct is there,
 * "extra" its three flags (prec, lcs, ue_prob), "channel2" the Current Channel Type 2 and
 * "eutran" the PLMN.
 *
 * Upstream has no tests of these builders.
 *
 * A message over C's 512 octets of room aborts in msgb_put(), as OSMO_ASSERT() does for an
 * IMSI over 32 characters, so there is no record of those. Nor is there for flags that C's
 * documentation asks callers to set (more_items), or classmarks longer than their arrays.
 *
 * Reference source revision: d2886bf3e648284ec798947b87f70022cf64d643
 */

#define _GNU_SOURCE
#include "message_records.h"

static const struct osmo_plmn_id eutran = { .mcc = 310, .mnc = 410, .mnc_3_digits = true };
static const struct gsm0808_speech_codec hr3 = { .fi = true, .type = GSM0808_SCT_HR3, .cfg = 0x0002 };
static const struct gsm0808_speech_codec_list bad_codecs = {
	.codec = { { .fi = true, .type = 5 } }, .len = 1,
};

static void optional_octet(const char *key, bool present, uint8_t octet)
{
	hex_arg(key, present ? &octet : NULL, 1);
}

static void octet_arg(const char *key, uint8_t octet)
{
	hex_arg(key, &octet, 1);
}

static void cell_arg(const char *key, const struct gsm0808_cell_id *cell)
{
	struct msgb *msg = msgb_alloc(512, "arg");

	element_arg(key, msg, gsm0808_enc_cell_id(msg, cell));
}

static struct gsm0808_cell_id cell_id(enum CELL_IDENT discr)
{
	const struct gsm0808_cell_id_list2 cil = cell_list(discr, 2);

	return (struct gsm0808_cell_id){ .id_discr = discr, .id = cil.id_list[1] };
}

static const enum CELL_IDENT kinds[] = {
	CELL_IDENT_WHOLE_GLOBAL, CELL_IDENT_LAC_AND_CI, CELL_IDENT_CI, CELL_IDENT_NO_CELL,
	CELL_IDENT_LAI_AND_LAC, CELL_IDENT_LAC, CELL_IDENT_BSS,
};

/* ---- Old BSS to New BSS Information ---- */

/* mask has the elements, flags the Extra Information. */
static struct gsm0808_old_bss_to_new_bss_info old_to_new(unsigned mask, unsigned flags)
{
	return (struct gsm0808_old_bss_to_new_bss_info){
		.extra_information_present = mask & 1,
		.extra_information = { .prec = flags & 1, .lcs = flags & 2, .ue_prob = flags & 4 },
		.current_channel_type_2_present = mask & 2,
		.current_channel_type_2 = { .mode = 0x01, .field = 0x08 },
		.last_eutran_plmn_id_present = mask & 4,
		.last_eutran_plmn_id = eutran,
	};
}

static void info_args(bool present, const struct gsm0808_old_bss_to_new_bss_info *i)
{
	const uint8_t channel[] = { i->current_channel_type_2.mode, i->current_channel_type_2.field };

	number_arg("info", present);
	if (present && i->extra_information_present)
		printf(",\"extra\":\"%d%d%d\"", i->extra_information.prec, i->extra_information.lcs,
		       i->extra_information.ue_prob);
	else
		text_arg("extra", "-");
	hex_arg("channel2", present && i->current_channel_type_2_present ? channel : NULL, 2);
	plmn_arg("eutran", present && i->last_eutran_plmn_id_present ? &i->last_eutran_plmn_id : NULL);
}

/* ---- Handover required ---- */

static void required(const struct gsm0808_handover_required *params)
{
	struct msgb *msg = msgb_alloc(2048, "arg");

	start("handover_required");
	number_arg("cause", params->cause);
	gsm0808_enc_cell_id_list2(msg, &params->cil);
	hex_arg("cells", msg->data + 2, msg->len - 2);
	msgb_free(msg);
	optional_octet("current_channel", params->current_channel_type_1_present, params->current_channel_type_1);
	optional_octet("speech_version", params->speech_version_used_present, params->speech_version_used);
	info_args(params->old_bss_to_new_bss_info_present, &params->old_bss_to_new_bss_info);
	finish(gsm0808_create_handover_required(params));
}

static const uint16_t long_causes[] = { 0x8000, 0x8041, 0xf0ff };

static void sweep_required(void)
{
	struct gsm0808_handover_required params = { .cil = cell_list(CELL_IDENT_LAC, 1) };

	for (unsigned cause = 0; cause <= 0xff; cause++) {
		params.cause = cause;
		required(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(long_causes); i++) {
		params.cause = long_causes[i];
		required(&params);
	}
	params.cause = GSM0808_CAUSE_BETTER_CELL;
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++)
		for (unsigned len = 0; len <= 3; len++) {
			bool bare = kinds[i] == CELL_IDENT_BSS || kinds[i] == CELL_IDENT_NO_CELL;

			params.cil = cell_list(kinds[i], bare ? 0 : len);
			required(&params);
		}
	params.cil = cell_list(CELL_IDENT_LAC, 2);
	for (unsigned mask = 0; mask < 8; mask++)
		for (unsigned elements = 0; elements < (mask & 4 ? 8 : 1); elements++) {
			params.current_channel_type_1_present = mask & 1;
			params.current_channel_type_1 = 0x18;
			params.speech_version_used_present = mask & 2;
			params.speech_version_used = GSM0808_PERM_FR3;
			params.old_bss_to_new_bss_info_present = mask & 4;
			params.old_bss_to_new_bss_info = old_to_new(elements, 2);
			required(&params);
		}
	for (unsigned flags = 0; flags < 8; flags++) {
		params.old_bss_to_new_bss_info = old_to_new(1, flags);
		required(&params);
	}
	/* 7 octets around the LACs, so 124 of them are the most. */
	params = (struct gsm0808_handover_required){ .cause = GSM0808_CAUSE_BETTER_CELL };
	for (unsigned len = 122; len <= 127; len++) {
		params.cil = cell_list(CELL_IDENT_LAC, len);
		required(&params);
	}
}

static void required_reject(uint16_t cause)
{
	const struct gsm0808_handover_required_reject params = { .cause = cause };

	start("handover_required_reject");
	number_arg("cause", cause);
	finish(gsm0808_create_handover_required_reject(&params));
}

static void sweep_required_reject(void)
{
	for (unsigned cause = 0; cause <= 0xff; cause++)
		required_reject(cause);
	for (size_t i = 0; i < ARRAY_SIZE(long_causes); i++)
		required_reject(long_causes[i]);
}

/* ---- Handover request ---- */

static void request(const struct gsm0808_handover_request *params)
{
	const struct osmo_gsm48_classmark *cm = &params->classmark_information;
	struct msgb *msg = msgb_alloc(512, "arg");

	start("handover_request");
	element_arg("channel_type", msg, gsm0808_enc_channel_type(msg, &params->channel_type));
	msg = msgb_alloc(512, "arg");
	element_arg("encryption", msg, gsm0808_enc_encrypt_info(msg, &params->encryption_information));
	hex_arg("classmark1", cm->classmark1_set ? &cm->classmark1 : NULL, 1);
	hex_arg("classmark2", cm->classmark2_len ? &cm->classmark2 : NULL, cm->classmark2_len);
	hex_arg("classmark3", cm->classmark3_len ? cm->classmark3 : NULL, cm->classmark3_len);
	cell_arg("serving", &params->cell_identifier_serving);
	cell_arg("target", &params->cell_identifier_target);
	number_arg("cause", params->cause);
	optional_octet("current_channel", params->current_channel_type_1_present, params->current_channel_type_1);
	octet_arg("speech_version", params->speech_version_used);
	octet_arg("chosen_algorithm", params->chosen_encryption_algorithm_serving);
	info_args(params->old_bss_to_new_bss_info_present, &params->old_bss_to_new_bss_info);
	hex_arg("raw", params->old_bss_to_new_bss_info_raw, params->old_bss_to_new_bss_info_raw_len);
	text_arg("imsi", params->imsi ? params->imsi : "-");
	address_arg(params->aoip_transport_layer);
	codecs_arg(params->codec_list_msc_preferred);
	if (params->call_id_present)
		number_arg("call_id", params->call_id);
	else
		text_arg("call_id", "-");
	hex_arg("kc128", params->kc128_present ? params->kc128 : NULL, 16);
	hex_arg("gcr", params->global_call_reference, params->global_call_reference_len);
	finish(gsm0808_create_handover_request(params));
}

static struct gsm0808_handover_request base_request(void)
{
	return (struct gsm0808_handover_request){
		.channel_type = {
			.ch_indctr = GSM0808_CHAN_SPEECH, .ch_rate_type = GSM0808_SPEECH_HALF_PREF,
			.perm_spch = { GSM0808_PERM_HR3, GSM0808_PERM_FR3 }, .perm_spch_len = 2,
		},
		.encryption_information = { .perm_algo = { GSM0808_ALG_ID_A5_0 }, .perm_algo_len = 1 },
		.classmark_information = {
			.classmark2_len = 3,
			.classmark2 = { .pwr_lev = 3, .es_ind = 1, .rev_lev = 2, .ps_cap = 1, .a5_3 = 1 },
		},
		.cell_identifier_serving = cell_id(CELL_IDENT_WHOLE_GLOBAL),
		.cell_identifier_target = cell_id(CELL_IDENT_LAC_AND_CI),
		.cause = GSM0808_CAUSE_BETTER_CELL,
	};
}

#define OPTIONS 11

/* The request with the optional elements in mask. */
static void request_with(unsigned mask, const struct sockaddr_storage *ss)
{
	static const uint8_t gcr[] = { 3, 1, 2, 3, 2, 0xfe, 0xed, 5, 5, 6, 7, 8, 9 };
	const struct gsm0808_speech_codec_list some = codecs(1, 1);
	struct gsm0808_handover_request params = base_request();

	params.current_channel_type_1_present = mask & 1;
	params.current_channel_type_1 = 0x19;
	params.speech_version_used = mask & 2 ? GSM0808_PERM_HR3 : 0;
	params.chosen_encryption_algorithm_serving = mask & 4 ? GSM0808_ALG_ID_A5_3 : 0;
	params.old_bss_to_new_bss_info_present = mask & 8;
	params.old_bss_to_new_bss_info = old_to_new(7, 5);
	if (mask & 16) {
		params.old_bss_to_new_bss_info_raw = pattern;
		params.old_bss_to_new_bss_info_raw_len = 6;
	}
	params.imsi = mask & 32 ? "001010123456789" : NULL;
	params.aoip_transport_layer = mask & 64 ? ss : NULL;
	params.codec_list_msc_preferred = mask & 128 ? &some : NULL;
	params.call_id_present = mask & 256;
	params.call_id = 0x01020304;
	params.more_items = params.kc128_present = mask & 512;
	memcpy(params.kc128, pattern, sizeof(params.kc128));
	params.global_call_reference = mask & 1024 ? gcr : NULL;
	params.global_call_reference_len = mask & 1024 ? sizeof(gcr) : 0;
	request(&params);
}

static void sweep_request(void)
{
	static const struct gsm0808_channel_type types[] = {
		{ .ch_indctr = GSM0808_CHAN_DATA, .ch_rate_type = GSM0808_DATA_FULL_BM,
		  .data_rate = 0x10, .data_rate_allowed_is_set = true, .data_rate_allowed = 0x0a },
		{ .ch_indctr = GSM0808_CHAN_SIGN, .ch_rate_type = GSM0808_SIGN_ANY },
	};
	const struct sockaddr_storage v4 = address(AF_INET), v6 = address(AF_INET6);
	struct gsm0808_handover_request params;
	struct gsm0808_speech_codec_list scl;

	/* No element, each one, each pair, and all of them. */
	request_with(0, &v4);
	for (unsigned a = 0; a < OPTIONS; a++)
		for (unsigned b = a; b < OPTIONS; b++)
			request_with(1 << a | 1 << b, b & 1 ? &v6 : &v4);
	request_with((1 << OPTIONS) - 1, &v6);

	for (size_t i = 0; i < ARRAY_SIZE(types); i++) {
		params = base_request();
		params.channel_type = types[i];
		request(&params);
	}
	for (unsigned algo = 1; algo <= 8; algo++)
		for (unsigned key_len = 0; key_len <= 8; key_len += 8) {
			params = base_request();
			params.encryption_information.perm_algo[1] = algo;
			params.encryption_information.perm_algo_len = 2;
			params.encryption_information.key_len = key_len;
			memcpy(params.encryption_information.key, pattern, key_len);
			request(&params);
		}
	for (unsigned cm1 = 0; cm1 <= 1; cm1++)
		for (unsigned len2 = 0; len2 <= 3; len2++)
			for (unsigned len3 = 0; len3 <= 14; len3 += len3 == 0 ? 1 : 13) {
				struct osmo_gsm48_classmark *cm;

				params = base_request();
				cm = &params.classmark_information;
				cm->classmark1_set = cm1;
				memset(&cm->classmark1, 0x33, 1);
				cm->classmark2_len = len2;
				cm->classmark3_len = len3;
				memcpy(cm->classmark3, pattern, len3);
				request(&params);
			}
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++) {
		params = base_request();
		params.cell_identifier_serving = cell_id(kinds[i]);
		request(&params);
		params = base_request();
		params.cell_identifier_target = cell_id(kinds[i]);
		request(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(long_causes); i++) {
		params = base_request();
		params.cause = long_causes[i];
		request(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(imsis); i++) {
		params = base_request();
		params.imsi = imsis[i];
		request(&params);
	}
	/* 35 octets without them, so 218 octets of raw information or codecs are the most. */
	for (unsigned len = 0; len <= 220; len += len < 200 ? 107 : 1) {
		params = base_request();
		params.old_bss_to_new_bss_info_raw = pattern;
		params.old_bss_to_new_bss_info_raw_len = len;
		request(&params);
	}
	params = base_request();
	params.codec_list_msc_preferred = &scl;
	scl = bad_codecs;
	request(&params);
	for (unsigned plain = 214; plain <= 220; plain++) {
		scl = codecs(0, plain);
		request(&params);
	}
}

/* ---- Handover request acknowledge ---- */

static void request_ack(const struct gsm0808_handover_request_ack *params)
{
	start("handover_request_ack");
	hex_arg("message", params->l3_info, params->l3_info_len);
	optional_octet("chosen_channel", params->chosen_channel_present, params->chosen_channel);
	octet_arg("chosen_algorithm", params->chosen_encr_alg);
	octet_arg("speech_version", params->chosen_speech_version);
	address_arg(params->aoip_transport_layer);
	codecs_arg(params->more_items && params->codec_list_bss_supported.len ?
		   &params->codec_list_bss_supported : NULL);
	codec_arg(params->speech_codec_chosen_present ? &params->speech_codec_chosen : NULL);
	finish(gsm0808_create_handover_request_ack2(params));
}

static void request_ack_old(size_t length, uint8_t channel, uint8_t algorithm, uint8_t speech)
{
	start("handover_request_ack_old");
	hex_arg("message", pattern, length);
	octet_arg("chosen_channel", channel);
	octet_arg("chosen_algorithm", algorithm);
	octet_arg("speech_version", speech);
	finish(gsm0808_create_handover_request_ack(pattern, length, channel, algorithm, speech));
}

static void sweep_request_ack(void)
{
	struct gsm0808_handover_request_ack params;

	for (unsigned mask = 0; mask < 64; mask++) {
		const struct sockaddr_storage ss = address(mask & 1 ? AF_INET6 : AF_INET);

		params = (struct gsm0808_handover_request_ack){
			.l3_info = pattern, .l3_info_len = 12,
			.chosen_channel_present = mask & 1, .chosen_channel = 0x98,
			.chosen_encr_alg = mask & 2 ? GSM0808_ALG_ID_A5_1 : 0,
			.chosen_speech_version = mask & 4 ? GSM0808_PERM_FR3 : 0,
			.aoip_transport_layer = mask & 8 ? &ss : NULL,
			.more_items = mask & 16,
			.speech_codec_chosen_present = mask & 32, .speech_codec_chosen = hr3,
		};
		if (mask & 16)
			params.codec_list_bss_supported = codecs(1, 1);
		request_ack(&params);
	}
	params = (struct gsm0808_handover_request_ack){ .chosen_channel_present = true };
	request_ack(&params);
	params.l3_info = pattern;
	request_ack(&params);
	/* 3 octets around the message, so 252 of it are the most. */
	for (unsigned length = 1; length <= 255; length += length < 246 ? 49 : 1) {
		params.l3_info_len = length;
		params.chosen_channel_present = false;
		request_ack(&params);
	}
	params.l3_info_len = 12;
	params.more_items = true;
	params.codec_list_bss_supported = bad_codecs;
	request_ack(&params);
	params.codec_list_bss_supported = codecs(0, 239);
	request_ack(&params);
	params.codec_list_bss_supported.len = 0;
	params.speech_codec_chosen_present = true;
	params.speech_codec_chosen = bad_codec;
	request_ack(&params);

	for (unsigned channel = 0; channel <= 0xff; channel += 17)
		request_ack_old(12, channel, 0, 0);
	request_ack_old(12, 0x98, GSM0808_ALG_ID_A5_3, GSM0808_PERM_FR3);
	request_ack_old(0, 0x98, 0, 0);
	for (size_t length = 248; length <= 255; length++)
		request_ack_old(length, 0x98, 0, 0);
}

/* ---- Handover command, detect and succeeded ---- */

static void command(size_t l3_len, const struct gsm0808_cell_id *cell, const uint8_t *raw, size_t raw_len)
{
	const struct gsm0808_handover_command params = {
		.l3_info = pattern, .l3_info_len = l3_len, .cell_identifier = *cell,
		.new_bss_to_old_bss_info_raw = raw, .new_bss_to_old_bss_info_raw_len = raw_len,
	};

	start("handover_command");
	hex_arg("message", pattern, l3_len);
	cell_arg("cell_id", cell);
	hex_arg("raw", raw, raw_len);
	finish(gsm0808_create_handover_command(&params));
}

static void sweep_command(void)
{
	const struct gsm0808_cell_id none = { .id_discr = CELL_IDENT_NO_CELL };

	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++) {
		const struct gsm0808_cell_id cell = cell_id(kinds[i]);

		command(12, &cell, NULL, 0);
		command(12, &cell, pattern, 5);
	}
	for (size_t length = 0; length <= 255; length += length < 246 ? 41 : 1)
		command(length, &none, NULL, 0);
	/* 7 octets around the information and a message of 2, so 248 of it are the most. */
	for (size_t length = 0; length <= 260; length += length < 246 ? 41 : 1)
		command(2, &none, pattern, length);
}

/* ---- Handover complete, failure and performed ---- */

static void complete(const struct gsm0808_handover_complete *params)
{
	start("handover_complete");
	optional_octet("rr_cause", params->rr_cause_present, params->rr_cause);
	codec_arg(params->speech_codec_chosen_present ? &params->speech_codec_chosen : NULL);
	codecs_arg(params->codec_list_bss_supported.len ? &params->codec_list_bss_supported : NULL);
	optional_octet("chosen_algorithm", params->chosen_encr_alg_present, params->chosen_encr_alg);
	optional_octet("chosen_channel", params->chosen_channel_present, params->chosen_channel);
	optional_octet("lcls_status", params->lcls_bss_status_present, params->lcls_bss_status);
	finish(gsm0808_create_handover_complete(params));
}

static void sweep_complete(void)
{
	struct gsm0808_handover_complete params;

	for (unsigned mask = 0; mask < 64; mask++) {
		params = (struct gsm0808_handover_complete){
			.rr_cause_present = mask & 1, .rr_cause = mask,
			.speech_codec_chosen_present = mask & 2, .speech_codec_chosen = hr3,
			.chosen_encr_alg_present = mask & 8, .chosen_encr_alg = GSM0808_ALG_ID_A5_3,
			.chosen_channel_present = mask & 16, .chosen_channel = 0x98,
			.lcls_bss_status_present = mask & 32,
			.lcls_bss_status = GSM0808_LCLS_STS_LOCALLY_SWITCHED,
		};
		if (mask & 4)
			params.codec_list_bss_supported = codecs(1, 1);
		complete(&params);
	}
	params = (struct gsm0808_handover_complete){ .chosen_encr_alg_present = true };
	complete(&params);
	params = (struct gsm0808_handover_complete){
		.lcls_bss_status_present = true, .lcls_bss_status = GSM0808_LCLS_STS_NA,
	};
	complete(&params);
	params = (struct gsm0808_handover_complete){
		.speech_codec_chosen_present = true, .speech_codec_chosen = bad_codec,
	};
	complete(&params);
	params = (struct gsm0808_handover_complete){ .codec_list_bss_supported = bad_codecs };
	complete(&params);
	/* With and without the RR cause and the channel around the longest message. */
	for (unsigned plain = 245; plain <= 252; plain++)
		for (unsigned mask = 0; mask < 4; mask++) {
			params = (struct gsm0808_handover_complete){
				.rr_cause_present = mask & 1, .rr_cause = 0x65,
				.chosen_channel_present = mask & 2, .chosen_channel = 0x98,
				.codec_list_bss_supported = codecs(0, plain),
			};
			complete(&params);
		}
}

static void failure(uint16_t cause, const uint8_t *rr_cause, const struct gsm0808_speech_codec_list *scl)
{
	struct gsm0808_handover_failure params = {
		.cause = cause, .rr_cause_present = rr_cause, .rr_cause = rr_cause ? *rr_cause : 0,
	};

	if (scl)
		params.codec_list_bss_supported = *scl;
	start("handover_failure");
	number_arg("cause", cause);
	hex_arg("rr_cause", rr_cause, 1);
	codecs_arg(scl);
	finish(gsm0808_create_handover_failure(&params));
}

static void sweep_failure(void)
{
	static const uint8_t rr_causes[] = { 0, 0x65, 0xff };
	const struct gsm0808_speech_codec_list some = codecs(1, 1);

	for (unsigned cause = 0; cause <= 0xff; cause++)
		failure(cause, NULL, NULL);
	for (size_t i = 0; i < ARRAY_SIZE(long_causes); i++)
		failure(long_causes[i], NULL, NULL);
	for (size_t i = 0; i < ARRAY_SIZE(rr_causes); i++) {
		failure(0x21, &rr_causes[i], NULL);
		failure(0x21, &rr_causes[i], &some);
	}
	failure(0x21, NULL, &some);
	failure(0x21, NULL, &bad_codecs);
	for (unsigned plain = 244; plain <= 250; plain++) {
		const struct gsm0808_speech_codec_list scl = codecs(0, plain);

		failure(0x21, NULL, &scl);
		failure(0x21, &rr_causes[1], &scl);
	}
}

static void performed(const struct gsm0808_handover_performed *params)
{
	start("handover_performed");
	number_arg("cause", params->cause);
	cell_arg("cell_id", &params->cell_id);
	optional_octet("chosen_channel", params->chosen_channel_present, params->chosen_channel);
	optional_octet("chosen_algorithm", params->chosen_encr_alg_present, params->chosen_encr_alg);
	optional_octet("speech_version", params->speech_version_chosen_present, params->speech_version_chosen);
	codec_arg(params->speech_codec_chosen_present ? &params->speech_codec_chosen : NULL);
	optional_octet("lcls_status", params->lcls_bss_status_present, params->lcls_bss_status);
	finish(gsm0808_create_handover_performed(params));
}

static void sweep_performed(void)
{
	const struct gsm0808_handover_performed base = {
		.cause = GSM0808_CAUSE_UPLINK_QUALITY, .cell_id = cell_id(CELL_IDENT_WHOLE_GLOBAL),
	};
	struct gsm0808_handover_performed params = base;

	for (unsigned cause = 0; cause <= 0xff; cause++) {
		params.cause = cause;
		performed(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(long_causes); i++) {
		params.cause = long_causes[i];
		performed(&params);
	}
	for (size_t i = 0; i < ARRAY_SIZE(kinds); i++) {
		params = base;
		params.cell_id = cell_id(kinds[i]);
		performed(&params);
	}
	for (unsigned mask = 0; mask < 32; mask++) {
		params = base;
		params.chosen_channel_present = mask & 1;
		params.chosen_channel = 0x99;
		params.chosen_encr_alg_present = mask & 2;
		params.chosen_encr_alg = GSM0808_ALG_ID_A5_1;
		params.speech_version_chosen_present = mask & 4;
		params.speech_version_chosen = GSM0808_PERM_HR3;
		params.speech_codec_chosen_present = mask & 8;
		params.speech_codec_chosen = hr3;
		params.lcls_bss_status_present = mask & 16;
		params.lcls_bss_status = GSM0808_LCLS_STS_NO_LONGER_LS;
		performed(&params);
	}
	params = base;
	params.chosen_encr_alg_present = true;
	performed(&params);
	params = base;
	params.lcls_bss_status_present = true;
	params.lcls_bss_status = GSM0808_LCLS_STS_NA;
	performed(&params);
	params = base;
	params.speech_codec_chosen_present = true;
	params.speech_codec_chosen = bad_codec;
	performed(&params);
}

int main(void)
{
	fill_pattern();
	printf("{\"schema\":\"gsm0808_handover-v1\",\"libosmocore_commit\":\"" COMMIT "\"}\n");
	sweep_required();
	sweep_required_reject();
	sweep_request();
	sweep_request_ack();
	sweep_command();
	start("handover_detect");
	finish(gsm0808_create_handover_detect());
	start("handover_succeeded");
	finish(gsm0808_create_handover_succeeded());
	sweep_complete();
	sweep_failure();
	sweep_performed();
	return EXIT_SUCCESS;
}
