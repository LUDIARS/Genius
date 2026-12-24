// Domain: ingest-pipeline
//ingest の options の検査・distill_runs.notes の JSON・logs/ingest.jsonl の 1 行・toISOString (DB を使わない部分)
#include <string>
#include <vector>

#include "check.hpp"
#include "ingest/ingest_options.hpp"
#include "ingest/ingest_types.hpp"
#include "ingest/run_notes.hpp"
#include "text/js_iso_string.hpp"

using namespace gn::ingest;

GN_TEST("plans Tier 1 by default and Tier 1 plus Tier 2 with tier2=true") {
	GN_CHECK(normalize_ingest_options({}).sources == (std::vector<std::string>{ "memory", "session-logs", "channel-archives", "review", "memoria" }));
	IngestOptions tier2;
	tier2.tier2 = true;
	const auto plan = normalize_ingest_options(tier2);
	const std::vector<std::string> expected{ "memory", "session-logs", "channel-archives", "review", "memoria", "claude-jsonl", "codex-jsonl" };
	GN_CHECK(plan.sources == expected);
	GN_CHECK(!plan.budget_files.has_value());
}

GN_TEST("keeps the caller's source order and drops repeats") {
	IngestOptions options;
	options.sources = std::vector<std::string>{ "review", "memory", "review" };
	const std::vector<std::string> expected{ "review", "memory" };
	GN_CHECK(normalize_ingest_options(options).sources == expected);
}

GN_TEST("rejects the option combinations the Node service rejects") {
	IngestOptions retry;
	retry.retry_failed = true;
	retry.tier2 = true;
	retry.budget_files = 5;
	GN_CHECK_THROWS_WITH(normalize_ingest_options(retry), IngestValidationError, "retryFailed does not accept budgetFiles");
	IngestOptions zero;
	zero.tier2 = true;
	zero.budget_files = 0;
	GN_CHECK_THROWS_WITH(normalize_ingest_options(zero), IngestValidationError, "budgetFiles must be a positive integer");
	IngestOptions no_tier2;
	no_tier2.budget_files = 5;
	GN_CHECK_THROWS_WITH(normalize_ingest_options(no_tier2), IngestValidationError, "budgetFiles requires tier2=true");
	IngestOptions empty;
	empty.sources = std::vector<std::string>{};
	GN_CHECK_THROWS_WITH(normalize_ingest_options(empty), IngestValidationError, "At least one ingest source is required");
	IngestOptions tier_two_only;
	tier_two_only.sources = std::vector<std::string>{ "claude-jsonl" };
	GN_CHECK_THROWS_WITH(normalize_ingest_options(tier_two_only), IngestValidationError, "Tier 2 source requires tier2=true: claude-jsonl");
	IngestOptions unknown;
	unknown.sources = std::vector<std::string>{ "diary" };
	GN_CHECK_THROWS_WITH(normalize_ingest_options(unknown), IngestValidationError, "Unknown ingest source: diary");
}

GN_TEST("writes run notes with the Node key order and reads them back") {
	const RunNotes notes{ .status = "completed", .error = std::nullopt, .failed_documents = 2, .elegantia = IngestElegantiaStats{ .registered = 3, .failed = 1 } };
	const std::string encoded = encode_run_notes(notes);
	GN_CHECK_EQ(encoded, std::string(R"({"status":"completed","error":null,"failedDocuments":2,"elegantia":{"registered":3,"failed":1}})"));
	GN_CHECK(decode_run_notes(encoded, "run-1") == notes);
	GN_CHECK_EQ(encode_run_notes({ .status = "failed", .error = "boom", .failed_documents = 0, .elegantia = std::nullopt }),
		std::string(R"({"status":"failed","error":"boom","failedDocuments":0,"elegantia":null})"));
}

GN_TEST("reads legacy notes without failedDocuments or elegantia as 0 and null") {
	const RunNotes legacy = decode_run_notes(std::string(R"({"status":"completed","error":null})"), "run-1");
	GN_CHECK_EQ(legacy.failed_documents, std::int64_t{ 0 });
	GN_CHECK(!legacy.elegantia.has_value());
}

GN_TEST("rejects broken notes with the run id in the message") {
	GN_CHECK_THROWS_WITH(decode_run_notes(std::nullopt, "run-9"), std::runtime_error, "Ingest run run-9 has no status notes");
	GN_CHECK_THROWS_WITH(decode_run_notes(std::string("{"), "run-9"), std::runtime_error, "invalid notes JSON");
	GN_CHECK_THROWS_WITH(decode_run_notes(std::string(R"({"status":"paused","error":null})"), "run-9"), std::runtime_error, "invalid status");
	GN_CHECK_THROWS_WITH(decode_run_notes(std::string(R"({"status":"completed"})"), "run-9"), std::runtime_error, "invalid error field");
	GN_CHECK_THROWS_WITH(decode_run_notes(std::string(R"({"status":"completed","error":null,"failedDocuments":1.5})"), "run-9"),
		std::runtime_error, "invalid failedDocuments field");
	GN_CHECK_THROWS_WITH(decode_run_notes(std::string(R"({"status":"completed","error":null,"elegantia":{"registered":-1,"failed":0}})"), "run-9"),
		std::runtime_error, "invalid elegantia field");
}

GN_TEST("writes an ingest log line in the order the Node spreads produce") {
	IngestLogEntry entry{
		.at = "1970-01-01T00:00:00.001Z",
		.run_id = "run-1",
		.source = "memory",
		.event = "document-failed",
		.reason = "boom",
		.totals = {},
		.source_ref = "memory:bad.md",
		.error_kind = "processing-failed",
		.elegantia = std::nullopt,
	};
	GN_CHECK_EQ(ingest_log_line(entry), std::string(R"({"at":"1970-01-01T00:00:00.001Z","runId":"run-1","source":"memory","event":"document-failed","reason":"boom",)"
		R"("filesProcessed":0,"cardsCreated":0,"cardsMerged":0,"skipped":0,"sourceRef":"memory:bad.md","errorKind":"processing-failed"})" "\n"));
	IngestLogEntry flushed{
		.at = "x", .run_id = "r", .source = "memory", .event = "elegantia-flushed", .reason = std::nullopt, .totals = {},
		.source_ref = std::nullopt, .error_kind = std::nullopt, .elegantia = IngestElegantiaStats{ .registered = 2, .failed = 1 },
	};
	GN_CHECK_EQ(ingest_log_line(flushed), std::string(R"({"at":"x","runId":"r","source":"memory","event":"elegantia-flushed",)"
		R"("filesProcessed":0,"cardsCreated":0,"cardsMerged":0,"skipped":0,"elegantia":{"registered":2,"failed":1}})" "\n"));
}

GN_TEST("spells dates like Date#toISOString") {
	GN_CHECK_EQ(gn::text::js_iso_string(0), std::string("1970-01-01T00:00:00.000Z"));
	GN_CHECK_EQ(gn::text::js_iso_string(1), std::string("1970-01-01T00:00:00.001Z"));
	GN_CHECK_EQ(gn::text::js_iso_string(1'765'800'000'123), std::string("2025-12-15T12:00:00.123Z"));
	GN_CHECK_EQ(gn::text::js_iso_string(951'782'400'000), std::string("2000-02-29T00:00:00.000Z"));
	GN_CHECK_EQ(gn::text::js_iso_string(-1), std::string("1969-12-31T23:59:59.999Z"));
	GN_CHECK_EQ(gn::text::js_iso_string(253'402'300'800'000), std::string("+010000-01-01T00:00:00.000Z"));
	GN_CHECK_EQ(gn::text::js_iso_string(-62'198'755'200'000), std::string("-000001-01-01T00:00:00.000Z"));
	GN_CHECK_THROWS_WITH(gn::text::js_iso_string(8'640'000'000'000'001), std::out_of_range, "Invalid time value");
}

GN_TEST_MAIN()
