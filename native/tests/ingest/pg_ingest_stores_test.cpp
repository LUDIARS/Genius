// Domain: ingest-pipeline
//ingest の cursor・run・失敗した文書の PostgreSQL 版 (src/ingest/sqlite-ingest-stores.ts と sqlite-ingest-failure-store.ts の読み書き)
#include <string>
#include <vector>

#include "check.hpp"
#include "ingest/pg_ingest_failure_store.hpp"
#include "ingest/pg_ingest_run_store.hpp"
#include "ingest/pg_ingest_state_store.hpp"
#include "pg_migrated_session.hpp"
#include "readers/reader_error.hpp"

using namespace gn;
using namespace gn::ingest;

namespace {

IngestFailureInput failure(const std::string& source, const std::string& locator, double mtime_ms, const std::string& run_id) {
	return {
		.source = source,
		.locator = locator,
		.mtime_ms = mtime_ms,
		.native_id = std::nullopt,
		.run_id = run_id,
		.error_kind = "processing-failed",
		.error_message = "boom",
	};
}

}

GN_TEST("keeps a fractional mtime exactly so --retry-failed rebuilds the same descriptor") {
	test::PgMigratedSession db;
	PgIngestFailureStore failures(*db.pool, [] { return std::int64_t{ 10 }; });
	failures.record(failure("claude-jsonl", "project/session.jsonl", 1'765'800'000'123.4567, "run-1"));
	const auto unresolved = failures.list_unresolved();
	GN_CHECK_EQ(unresolved.size(), std::size_t{ 1 });
	GN_CHECK_EQ(unresolved[0].mtime_ms, 1'765'800'000'123.4567);
	GN_CHECK_EQ(unresolved[0].failed_at, std::int64_t{ 10 });
}

GN_TEST("re-records a known document as unresolved under the latest run") {
	test::PgMigratedSession db;
	std::int64_t now = 1;
	PgIngestFailureStore failures(*db.pool, [&] { return now; });
	failures.record(failure("memory", "a.md", 1, "run-1"));
	now = 2;
	failures.resolve("memory", "a.md");
	GN_CHECK_EQ(failures.count_unresolved(), std::int64_t{ 0 });
	now = 3;
	auto again = failure("memory", "a.md", 5, "run-2");
	again.native_id = "manifest.json";
	again.error_kind = "source-read-failed";
	failures.record(again);
	const auto unresolved = failures.list_unresolved({ "memory" });
	GN_CHECK_EQ(unresolved.size(), std::size_t{ 1 });
	GN_CHECK_EQ(unresolved[0].run_id, std::string("run-2"));
	GN_CHECK(unresolved[0].native_id == std::optional<std::string>("manifest.json"));
	GN_CHECK_EQ(unresolved[0].error_kind, std::string("source-read-failed"));
	GN_CHECK_EQ(unresolved[0].failed_at, std::int64_t{ 3 });
	GN_CHECK(!unresolved[0].resolved_at.has_value());
}

GN_TEST("lists unresolved failures by time, then source and locator in byte order, filtered by source") {
	test::PgMigratedSession db;
	std::int64_t now = 1;
	PgIngestFailureStore failures(*db.pool, [&] { return now; });
	failures.record(failure("review", "b.md", 1, "run-1"));
	failures.record(failure("memory", "a.md", 1, "run-1"));
	failures.record(failure("memory", "B.md", 1, "run-1"));
	now = 0;
	failures.record(failure("memoria", "z.md", 1, "run-1"));
	std::vector<std::string> order;
	for (const auto& record : failures.list_unresolved()) order.push_back(record.source + ":" + record.locator);
	GN_CHECK(order == (std::vector<std::string>{ "memoria:z.md", "memory:B.md", "memory:a.md", "review:b.md" }));
	GN_CHECK_EQ(failures.count_unresolved({ "memory", "review" }), std::int64_t{ 3 });
	GN_CHECK_EQ(failures.list_unresolved({ "review" }).size(), std::size_t{ 1 });
}

GN_TEST("refuses rows whose source or error kind is outside the vocabulary") {
	test::PgMigratedSession db;
	db.session.execute(
		"INSERT INTO ingest_failures(source, locator, mtime_ms, native_id, run_id, error_kind, error_message, failed_at, resolved_at)\n"
		"VALUES ('memory', 'a.md', 1, NULL, 'run-1', 'exploded', 'x', 1, NULL)");
	PgIngestFailureStore failures(*db.pool);
	GN_CHECK_THROWS_WITH(failures.list_unresolved(), std::runtime_error, "ingest_failures contains an invalid error kind: exploded");
}

GN_TEST("creates, progresses and finishes a run with its notes") {
	test::PgMigratedSession db;
	std::int64_t now = 100;
	PgIngestRunStore runs(*db.pool, { .clock = [&] { return now; }, .id_factory = [] { return std::string("RUN1"); } });
	const auto created = runs.create({ "memory", "review" });
	GN_CHECK(runs.get("RUN1") == std::optional<IngestRunRecord>(created));
	GN_CHECK_EQ(created.status, std::string("running"));

	runs.progress("RUN1", { .files_processed = 2, .cards_created = 1, .cards_merged = 1, .skipped = 0 });
	GN_CHECK_EQ(runs.get("RUN1")->totals.files_processed, std::int64_t{ 2 });
	GN_CHECK(!runs.get("RUN1")->finished_at.has_value());

	now = 200;
	runs.finish("RUN1", { .files_processed = 3, .cards_created = 2, .cards_merged = 1, .skipped = 1 }, "completed-with-errors", 1,
		IngestElegantiaStats{ .registered = 4, .failed = 0 });
	const auto finished = runs.get("RUN1");
	GN_CHECK_EQ(finished->status, std::string("completed-with-errors"));
	GN_CHECK(finished->finished_at == std::optional<std::int64_t>(200));
	GN_CHECK_EQ(finished->failed_documents, std::int64_t{ 1 });
	GN_CHECK(finished->elegantia == std::optional<IngestElegantiaStats>(IngestElegantiaStats{ .registered = 4, .failed = 0 }));
	GN_CHECK(finished->sources == (std::vector<std::string>{ "memory", "review" }));
	const auto notes = db.session.query("SELECT source, notes FROM distill_runs WHERE id = 'RUN1'");
	GN_CHECK_EQ(*notes[0][0], std::string("memory,review"));
	GN_CHECK_EQ(*notes[0][1], std::string(R"({"status":"completed-with-errors","error":null,"failedDocuments":1,"elegantia":{"registered":4,"failed":0}})"));

	runs.fail("RUN1", {}, "Ingest failed: processing-failed; source=memory", 2);
	const auto failed = runs.get("RUN1");
	GN_CHECK_EQ(failed->status, std::string("failed"));
	GN_CHECK(failed->error == std::optional<std::string>("Ingest failed: processing-failed; source=memory"));
	GN_CHECK(!failed->elegantia.has_value());
}

GN_TEST("reads a run row written before failedDocuments and elegantia existed") {
	test::PgMigratedSession db;
	db.session.execute(
		"INSERT INTO distill_runs(id, source, files_processed, cards_created, cards_merged, skipped, started_at, finished_at, notes)\n"
		"VALUES ('OLD', 'memory', 1, 1, 0, 0, 5, 6, '{\"status\":\"completed\",\"error\":null}')");
	PgIngestRunStore runs(*db.pool);
	const auto old = runs.get("OLD");
	GN_CHECK_EQ(old->failed_documents, std::int64_t{ 0 });
	GN_CHECK(!old->elegantia.has_value());
	GN_CHECK(!runs.get("MISSING").has_value());
}

GN_TEST("終わりを書けなかった run だけを、進み具合を残して閉じる") {
	test::PgMigratedSession db;
	int next = 0;
	std::int64_t now = 10;
	PgIngestRunStore runs(*db.pool, { .clock = [&] { return now; }, .id_factory = [&] { return "RUN" + std::to_string(++next); } });
	PgIngestFailureStore failures(*db.pool, [] { return std::int64_t{ 1 }; });
	runs.create({ "memory" });
	runs.create({ "review" });
	runs.create({ "memoria" });
	runs.finish("RUN2", {}, "completed", 0, std::nullopt);
	runs.progress("RUN1", { .files_processed = 4, .cards_created = 2, .cards_merged = 1, .skipped = 0 });
	failures.record(failure("memory", "a.md", 1, "RUN1"));
	db.session.execute("UPDATE distill_runs SET notes = 'broken' WHERE id = 'RUN1'");
	now = 20;
	GN_CHECK(runs.fail_unfinished({ "RUN3" }, "Ingest failed: interrupted") == std::vector<std::string>{ "RUN1" });
	const auto closed = runs.get("RUN1");
	GN_CHECK_EQ(closed->status, std::string("failed"));
	GN_CHECK_EQ(*closed->error, std::string("Ingest failed: interrupted"));
	GN_CHECK_EQ(*closed->finished_at, std::int64_t{ 20 });
	GN_CHECK_EQ(closed->totals.files_processed, std::int64_t{ 4 });
	GN_CHECK_EQ(closed->failed_documents, std::int64_t{ 1 });
	GN_CHECK_EQ(runs.get("RUN2")->status, std::string("completed"));
	GN_CHECK_EQ(runs.get("RUN3")->status, std::string("running"));
	GN_CHECK(runs.fail_unfinished({ "RUN3" }, "x").empty());
}

GN_TEST("rejects writes to an unknown run and rows with a broken source list") {
	test::PgMigratedSession db;
	PgIngestRunStore runs(*db.pool);
	GN_CHECK_THROWS_WITH(runs.progress("NOPE", {}), std::runtime_error, "Unknown ingest run: NOPE");
	GN_CHECK_THROWS_WITH(runs.finish("NOPE", {}, "completed", 0, std::nullopt), std::runtime_error, "Unknown ingest run: NOPE");
	GN_CHECK_THROWS_WITH(runs.fail("NOPE", {}, "x", 0), std::runtime_error, "Unknown ingest run: NOPE");
	GN_CHECK_THROWS_WITH(runs.finish("NOPE", {}, "failed", 0, std::nullopt), std::invalid_argument, "completed or completed-with-errors");
	db.session.execute(
		"INSERT INTO distill_runs(id, source, files_processed, cards_created, cards_merged, skipped, started_at, finished_at, notes)\n"
		"VALUES ('BAD', 'memory,diary', 0, 0, 0, 0, 1, NULL, '{\"status\":\"running\",\"error\":null}')");
	GN_CHECK_THROWS_WITH(runs.get("BAD"), std::runtime_error, "distill_runs contains invalid source list: memory,diary");
}

GN_TEST("stores the reader cursor per source in the Node JSON form") {
	test::PgMigratedSession db;
	std::int64_t now = 7;
	PgIngestStateStore state(*db.pool, [&] { return now; });
	GN_CHECK(!state.get("memory").has_value());
	readers::ReaderCursor cursor;
	cursor.mtime_ms = 12.5;
	cursor.locator = "notes/a.md";
	state.set("memory", cursor);
	GN_CHECK(state.get("memory") == std::optional<readers::ReaderCursor>(cursor));
	now = 8;
	cursor.locator = "notes/b.md";
	state.set("memory", cursor);
	const auto rows = db.session.query("SELECT cursor, updated_at FROM ingest_state WHERE source = 'memory'");
	GN_CHECK_EQ(*rows[0][0], std::string(R"({"mtimeMs":12.5,"locator":"notes/b.md"})"));
	GN_CHECK_EQ(*rows[0][1], std::string("8"));
	db.session.execute("UPDATE ingest_state SET cursor = 'not json' WHERE source = 'memory'");
	GN_CHECK_THROWS(state.get("memory"));
}

GN_TEST_MAIN()
