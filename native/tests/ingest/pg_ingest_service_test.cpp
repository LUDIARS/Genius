// Domain: ingest-pipeline
//IngestService の運用の振る舞い (test/ingest/ingest-service.test.ts と ingest-elegantia-stats.test.ts の移植、PostgreSQL 版、W4b-3a)
#include <future>
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "ingest/pg_ingest_harness.hpp"
#include "readers/reader_error.hpp"

using namespace gn;
using namespace gn::ingest;
using test::PgIngestHarness;

namespace {

const readers::SourceDocumentDescriptor FIXTURE = test::descriptor_of("memory", 1, "fixture.md", 1);
const readers::SourceDocumentDescriptor TIER_TWO = test::descriptor_of("claude-jsonl", 2, "session.jsonl", 1);

//cursor が無ければ 1 件、あれば 0 件を返すリーダ (FixtureReader / TierTwoFixtureReader)
std::unique_ptr<test::ScriptedReader> fixture_reader(const readers::SourceDocumentDescriptor& descriptor, const std::string& content) {
	auto reader = std::make_unique<test::ScriptedReader>(descriptor.source, descriptor.tier);
	reader->list = [descriptor](const std::optional<readers::ReaderCursor>& cursor, const readers::ListDocumentsOptions&) {
		if (cursor) return readers::SourceDocumentBatch{ .documents = {}, .next_cursor = cursor };
		return readers::SourceDocumentBatch{ .documents = { descriptor }, .next_cursor = test::cursor_at(1, descriptor.locator) };
	};
	reader->read = [descriptor, content](const readers::SourceDocumentDescriptor&) { return test::document_of(descriptor, content); };
	return reader;
}

IngestOptions sources(std::vector<std::string> names) {
	IngestOptions options;
	options.sources = std::move(names);
	return options;
}

struct PlanTracker {
	std::mutex mutex;
	std::vector<std::string> resolved;
	test::FunctionResolver resolver{ [this](const std::string& source) -> readers::SourceReader* {
		const std::lock_guard lock(mutex);
		resolved.push_back(source);
		return nullptr;
	} };
	test::FunctionDistiller distiller{ [](const readers::SourceDocument&) { return test::cards(0); } };
};

class FixedRoute final : public IngestElegantiaRoute {
public:
	explicit FixedRoute(std::function<IngestElegantiaStats()> body) : body_(std::move(body)) {}
	IngestElegantiaStats flush() override { return body_(); }

private:
	std::function<IngestElegantiaStats()> body_;
};

}

GN_TEST("前のプロセスが残した run を閉じ、ログと通知に出す。自分の run には触れない") {
	PgIngestHarness h;
	h.runs.create({ "memory", "review" });
	h.failures.record({ .source = "memory", .locator = "a.md", .mtime_ms = 1, .native_id = std::nullopt, .run_id = "run-1",
		.error_kind = "processing-failed", .error_message = "x" });
	std::promise<void> release;
	const std::shared_future<void> released = release.get_future().share();
	const auto reader = fixture_reader(FIXTURE, "body");
	test::FunctionResolver resolver([&](const std::string&) -> readers::SourceReader* { return reader.get(); });
	test::FunctionDistiller distiller([&](const readers::SourceDocument&) {
		released.wait();
		return test::cards(1);
	});
	auto service = h.service({ .distiller = distiller, .readers = resolver, .notifier = &h.notifier });
	const auto own = service->start(sources({ "memory" }));
	const std::size_t closed = service->close_interrupted_runs();
	release.set_value();
	GN_CHECK_EQ(closed, std::size_t{ 1 });
	GN_CHECK_EQ(h.runs.get("run-1")->status, std::string("failed"));
	GN_CHECK_EQ(service->wait(own.id).status, std::string("completed"));
	GN_CHECK_EQ(*h.logger.find("run-failed")->reason, std::string("Ingest failed: interrupted"));
	const auto sent = h.notifier.notifications();
	GN_CHECK_EQ(sent.size(), std::size_t{ 1 });
	GN_CHECK_EQ(sent[0].run_id, std::string("run-1"));
	GN_CHECK_EQ(sent[0].status, std::string("failed"));
	GN_CHECK_EQ(sent[0].failed_documents, std::int64_t{ 1 });
	GN_CHECK_EQ(service->close_interrupted_runs(), std::size_t{ 0 });
}

GN_TEST("通知が失敗しても、残った run は閉じる") {
	PgIngestHarness h;
	h.runs.create({ "memory" });
	h.notifier.fail_with = "unreachable";
	test::FunctionResolver resolver([](const std::string&) -> readers::SourceReader* { return nullptr; });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(0); });
	auto service = h.service({ .distiller = distiller, .readers = resolver, .notifier = &h.notifier });
	GN_CHECK_EQ(service->close_interrupted_runs(), std::size_t{ 1 });
	GN_CHECK_EQ(h.runs.get("run-1")->status, std::string("failed"));
	GN_CHECK(h.logger.find("notify-failed").has_value());
}

GN_TEST("rejects missing source configuration before creating a run") {
	PgIngestHarness h;
	test::FunctionResolver resolver([](const std::string&) -> readers::SourceReader* { return nullptr; });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(0); });
	auto service = h.service({ .distiller = distiller, .readers = resolver });

	GN_CHECK_THROWS_WITH(service->start(sources({ "memory" })), IngestValidationError, "Ingest source is not configured: memory");
	GN_CHECK(!h.runs.get("run-1").has_value());
}

GN_TEST("skips an unconfigured source only with allowMissing and emits a warning") {
	PgIngestHarness h;
	test::FunctionResolver resolver([](const std::string&) -> readers::SourceReader* { return nullptr; });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(0); });
	auto service = h.service({ .distiller = distiller, .readers = resolver });

	IngestOptions options = sources({ "memory" });
	options.allow_missing = true;
	const auto run = service->start(options);
	const auto finished = service->wait(run.id);

	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK_EQ(finished.totals.skipped, std::int64_t{ 1 });
	GN_CHECK(h.warnings.messages() == std::vector<std::string>{ "Skipping unconfigured ingest source because allowMissing is enabled: memory" });
	const auto skipped = h.logger.find("source-skipped");
	GN_CHECK(skipped.has_value());
	GN_CHECK_EQ(skipped->source, std::string("memory"));
	GN_CHECK_EQ(skipped->totals.skipped, std::int64_t{ 1 });
}

GN_TEST("keeps Tier 2 out of the default plan without tier2=true") {
	PgIngestHarness h;
	PlanTracker tracker;
	auto service = h.service({ .distiller = tracker.distiller, .readers = tracker.resolver });
	IngestOptions options;
	options.allow_missing = true;
	(void)service->wait(service->start(options).id);
	GN_CHECK(tracker.resolved == (std::vector<std::string>{ "memory", "session-logs", "channel-archives", "review", "memoria" }));
}

GN_TEST("plans Tier 1 and Tier 2 when tier2=true omits an explicit source list") {
	PgIngestHarness h;
	PlanTracker tracker;
	auto service = h.service({ .distiller = tracker.distiller, .readers = tracker.resolver });
	IngestOptions options;
	options.tier2 = true;
	options.allow_missing = true;
	(void)service->wait(service->start(options).id);
	const std::vector<std::string> expected{ "memory", "session-logs", "channel-archives", "review", "memoria", "claude-jsonl", "codex-jsonl" };
	GN_CHECK(tracker.resolved == expected);
}

GN_TEST("runs Tier 2 without a budget and passes no cap to the reader") {
	PgIngestHarness h;
	auto reader = fixture_reader(TIER_TWO, "Synthetic transcript");
	test::FunctionResolver resolver([&](const std::string& source) -> readers::SourceReader* { return source == "claude-jsonl" ? reader.get() : nullptr; });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(1); });
	auto service = h.service({ .distiller = distiller, .readers = resolver });

	IngestOptions options = sources({ "claude-jsonl" });
	options.tier2 = true;
	const auto finished = service->wait(service->start(options).id);

	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK_EQ(finished.totals.files_processed, std::int64_t{ 1 });
	const auto received = reader->received_options();
	GN_CHECK_EQ(received.size(), std::size_t{ 1 });
	GN_CHECK(!received[0].budget_files.has_value());
}

GN_TEST("forwards an explicit budgetFiles to Tier 2 readers as before") {
	PgIngestHarness h;
	auto reader = fixture_reader(TIER_TWO, "Synthetic transcript");
	test::FunctionResolver resolver([&](const std::string& source) -> readers::SourceReader* { return source == "claude-jsonl" ? reader.get() : nullptr; });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(1); });
	auto service = h.service({ .distiller = distiller, .readers = resolver });

	IngestOptions options = sources({ "claude-jsonl" });
	options.tier2 = true;
	options.budget_files = 7;
	const auto finished = service->wait(service->start(options).id);

	GN_CHECK_EQ(finished.totals.files_processed, std::int64_t{ 1 });
	const auto received = reader->received_options();
	GN_CHECK(received.size() == 1 && received[0].budget_files == std::optional<double>(7));
}

GN_TEST("rejects a non-positive budgetFiles before creating a run") {
	PgIngestHarness h;
	auto reader = fixture_reader(TIER_TWO, "Synthetic transcript");
	test::FunctionResolver resolver([&](const std::string&) -> readers::SourceReader* { return reader.get(); });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(1); });
	auto service = h.service({ .distiller = distiller, .readers = resolver });
	IngestOptions options = sources({ "claude-jsonl" });
	options.tier2 = true;
	options.budget_files = 0;
	GN_CHECK_THROWS_WITH(service->start(options), IngestValidationError, "budgetFiles must be a positive integer");
	GN_CHECK(!h.runs.get("run-1").has_value());
}

GN_TEST("rejects budgetFiles without tier2 instead of silently ignoring the cap") {
	PgIngestHarness h;
	PlanTracker tracker;
	auto service = h.service({ .distiller = tracker.distiller, .readers = tracker.resolver });
	IngestOptions options = sources({ "memory" });
	options.budget_files = 5;
	options.allow_missing = true;
	GN_CHECK_THROWS_WITH(service->start(options), IngestValidationError, "budgetFiles requires tier2=true");
	GN_CHECK(!h.runs.get("run-1").has_value());
}

GN_TEST("records a zero-card document as skipped with a document-local reason") {
	PgIngestHarness h;
	auto reader = fixture_reader(FIXTURE, "Synthetic input");
	test::FunctionResolver resolver([&](const std::string& source) -> readers::SourceReader* { return source == "memory" ? reader.get() : nullptr; });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(0); });
	auto service = h.service({ .distiller = distiller, .readers = resolver });

	const auto finished = service->wait(service->start(sources({ "memory" })).id);

	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK(finished.totals == (IngestTotals{ .files_processed = 1, .cards_created = 0, .cards_merged = 0, .skipped = 1 }));
	const auto skipped = h.logger.find("document-skipped");
	GN_CHECK(skipped.has_value());
	GN_CHECK(skipped->source_ref == std::optional<std::string>("memory:fixture.md"));
	GN_CHECK(skipped->totals == (IngestTotals{ .files_processed = 1, .cards_created = 0, .cards_merged = 0, .skipped = 1 }));
	GN_CHECK(skipped->reason == std::optional<std::string>("no-cards-produced"));
	//cursor は進む (2 回目は何も読まない)
	GN_CHECK(h.state.get("memory") == std::optional<readers::ReaderCursor>(test::cursor_at(1, "fixture.md")));
}

GN_TEST("reflects per-document progress while the run is still running") {
	PgIngestHarness h;
	const std::vector<readers::SourceDocumentDescriptor> descriptors{ test::descriptor_of("memory", 1, "a.md", 1), test::descriptor_of("memory", 1, "b.md", 2) };
	test::ScriptedReader reader("memory", 1);
	reader.list = [&](const std::optional<readers::ReaderCursor>&, const readers::ListDocumentsOptions&) {
		return readers::SourceDocumentBatch{ .documents = descriptors, .next_cursor = test::cursor_at(2, "b.md") };
	};
	reader.read = [](const readers::SourceDocumentDescriptor& target) { return test::document_of(target, "Synthetic input"); };
	test::Gate second_document;
	std::atomic<int> distill_calls{ 0 };
	test::FunctionDistiller distiller([&](const readers::SourceDocument&) {
		if (distill_calls.fetch_add(1) == 1) second_document.wait();
		return test::cards(1);
	});
	test::FunctionResolver resolver([&](const std::string&) -> readers::SourceReader* { return &reader; });
	auto service = h.service({ .distiller = distiller, .readers = resolver });
	const test::OpenOnExit release_on_exit(second_document);

	const auto run = service->start(sources({ "memory" }));
	test::wait_until([&] {
		const auto current = h.runs.get(run.id);
		return current && current->status == "running"
			&& current->totals == IngestTotals{ .files_processed = 1, .cards_created = 1, .cards_merged = 0, .skipped = 0 };
	});

	second_document.open();
	const auto finished = service->wait(run.id);
	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK_EQ(finished.totals.files_processed, std::int64_t{ 2 });
}

GN_TEST("rejects a second run that overlaps an active source") {
	PgIngestHarness h;
	auto reader = fixture_reader(FIXTURE, "Synthetic input");
	test::Gate distillation;
	test::FunctionDistiller distiller([&](const readers::SourceDocument&) {
		distillation.wait();
		return test::cards(0);
	});
	test::FunctionResolver resolver([&](const std::string& source) -> readers::SourceReader* { return source == "memory" ? reader.get() : nullptr; });
	auto service = h.service({ .distiller = distiller, .readers = resolver });
	const test::OpenOnExit release_on_exit(distillation);

	const auto first = service->start(sources({ "memory" }));
	GN_CHECK_THROWS_WITH(service->start(sources({ "memory" })), IngestSourceBusyError, "already has an active run: memory");

	distillation.open();
	GN_CHECK_EQ(service->wait(first.id).status, std::string("completed"));
	//終われば同じ source をまた走らせられる
	GN_CHECK_EQ(service->wait(service->start(sources({ "memory" })).id).status, std::string("completed"));
}

GN_TEST("does not write source locators from failures into the log or stderr") {
	//source ごとの失敗は run を落とさず source ごとに隔離する (Memoria #696)。変わらない約束: ログと警告に locator
	//(絶対パスになり得る) を書き写さない
	PgIngestHarness h;
	const std::string private_locator = "C:/private/source.md";
	test::ScriptedReader reader("memory", 1);
	reader.list = [&](const std::optional<readers::ReaderCursor>&, const readers::ListDocumentsOptions&) -> readers::SourceDocumentBatch {
		throw readers::SourceReaderError("memory", "cannot read source", { .locator = private_locator });
	};
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(0); });
	test::FunctionResolver resolver([&](const std::string& source) -> readers::SourceReader* { return source == "memory" ? &reader : nullptr; });
	auto service = h.service({ .distiller = distiller, .readers = resolver });

	const auto run = service->start(sources({ "memory" }));
	const auto finished = service->wait(run.id);

	GN_CHECK_EQ(finished.status, std::string("completed-with-errors"));
	GN_CHECK(!finished.error.has_value());
	const auto failed = h.logger.find("source-failed");
	GN_CHECK(failed.has_value() && failed->source == "memory");
	GN_CHECK(h.logger.joined_lines().find(private_locator) == std::string::npos);
	GN_CHECK(h.warnings.messages() == std::vector<std::string>{
		"Ingest source failed (run " + run.id + "): memory — source-read-failed: [memory] cannot read source" });
	GN_CHECK(h.warnings.joined().find(private_locator) == std::string::npos);
}

GN_TEST("records the flush counts on the run and in the ingest log") {
	PgIngestHarness h;
	auto reader = fixture_reader(FIXTURE, "Synthetic input");
	test::FunctionResolver resolver([&](const std::string&) -> readers::SourceReader* { return reader.get(); });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(1); });
	FixedRoute route([] { return IngestElegantiaStats{ .registered = 2, .failed = 1 }; });
	auto service = h.service({ .distiller = distiller, .readers = resolver, .elegantia_route = &route });

	const auto finished = service->wait(service->start(sources({ "memory" })).id);

	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK_EQ(finished.totals.cards_created, std::int64_t{ 1 });
	GN_CHECK(finished.elegantia == std::optional<IngestElegantiaStats>(IngestElegantiaStats{ .registered = 2, .failed = 1 }));
	const auto flushed = h.logger.find("elegantia-flushed");
	GN_CHECK(flushed.has_value() && flushed->elegantia == std::optional<IngestElegantiaStats>(IngestElegantiaStats{ .registered = 2, .failed = 1 }));
}

GN_TEST("reports null when the integration is disabled") {
	PgIngestHarness h;
	auto reader = fixture_reader(FIXTURE, "Synthetic input");
	test::FunctionResolver resolver([&](const std::string&) -> readers::SourceReader* { return reader.get(); });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(1); });
	auto service = h.service({ .distiller = distiller, .readers = resolver });
	GN_CHECK(!service->wait(service->start(sources({ "memory" })).id).elegantia.has_value());
}

GN_TEST("keeps the run completed but logs a broken flush loudly") {
	PgIngestHarness h;
	auto reader = fixture_reader(FIXTURE, "Synthetic input");
	test::FunctionResolver resolver([&](const std::string&) -> readers::SourceReader* { return reader.get(); });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(1); });
	FixedRoute route([]() -> IngestElegantiaStats { throw std::range_error("outbox unreadable"); });
	auto service = h.service({ .distiller = distiller, .readers = resolver, .elegantia_route = &route });

	const auto finished = service->wait(service->start(sources({ "memory" })).id);

	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK(!finished.elegantia.has_value());
	GN_CHECK(h.warnings.any_contains("Elegantia outbox flush failed (std::range_error)"));
	GN_CHECK(!h.warnings.any_contains("outbox unreadable"));
	GN_CHECK(h.logger.find("elegantia-failed").has_value());
}

GN_TEST("stamps every log line with the ISO time of the service clock") {
	PgIngestHarness h;
	auto reader = fixture_reader(FIXTURE, "Synthetic input");
	test::FunctionResolver resolver([&](const std::string&) -> readers::SourceReader* { return reader.get(); });
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(1); });
	auto service = h.service({ .distiller = distiller, .readers = resolver });
	(void)service->wait(service->start(sources({ "memory" })).id);
	std::vector<std::string> events;
	for (const auto& entry : h.logger.entries()) {
		GN_CHECK_EQ(entry.at, std::string("1970-01-01T00:00:00.001Z"));
		events.push_back(entry.event);
	}
	GN_CHECK(events == (std::vector<std::string>{ "run-started", "source-started", "document-started", "document-completed", "run-completed" }));
}

GN_TEST_MAIN()
