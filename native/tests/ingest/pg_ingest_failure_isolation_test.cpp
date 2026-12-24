// Domain: ingest-pipeline
//ingest の失敗の隔離 (test/ingest/ingest-failure-isolation.test.ts の移植、PostgreSQL 版、W4b-3a、spec/feature/operations.md §4)
//  リーダの時間切れは偽の時計の代わりに上限を縮めて見る。C++ 版は時間切れの呼び出しが戻るまで同じリーダへ次を渡さないので、
//  返らない read_document の 2 件目は「前の呼び出しが戻っていない」で失敗する (bounded_reader_calls.hpp)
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

const std::string SECRET_BODY = "SECRET-DOCUMENT-BODY";
const readers::SourceDocumentDescriptor BAD = test::descriptor_of("memory", 1, "bad.md", 1);
const readers::SourceDocumentDescriptor GOOD = test::descriptor_of("memory", 1, "good.md", 2);

std::unique_ptr<test::ScriptedReader> two_document_reader() {
	auto reader = std::make_unique<test::ScriptedReader>("memory", 1);
	reader->list = [](const std::optional<readers::ReaderCursor>& cursor, const readers::ListDocumentsOptions&) {
		if (cursor) return readers::SourceDocumentBatch{ .documents = {}, .next_cursor = cursor };
		return readers::SourceDocumentBatch{ .documents = { BAD, GOOD }, .next_cursor = test::cursor_at(2, "good.md") };
	};
	reader->read = [](const readers::SourceDocumentDescriptor& descriptor) {
		return test::document_of(descriptor, descriptor.locator == "bad.md" ? SECRET_BODY : "Safe synthetic input");
	};
	return reader;
}

//review / memoria のようにリーダだけの native_id が要るリーダ
std::unique_ptr<test::ScriptedReader> native_id_reader() {
	auto reader = std::make_unique<test::ScriptedReader>("memory", 1);
	reader->list = [](const std::optional<readers::ReaderCursor>& cursor, const readers::ListDocumentsOptions&) {
		if (cursor) return readers::SourceDocumentBatch{ .documents = {}, .next_cursor = cursor };
		auto descriptor = BAD;
		descriptor.native_id = "manifests/2026-07-30.json";
		return readers::SourceDocumentBatch{ .documents = { descriptor }, .next_cursor = test::cursor_at(1, "bad.md") };
	};
	reader->read = [](const readers::SourceDocumentDescriptor& descriptor) {
		if (!descriptor.native_id) throw readers::SourceReaderError("memory", "descriptor has no manifest locator");
		return test::document_of(descriptor, SECRET_BODY);
	};
	return reader;
}

//悪い文書で、文面に本文の断片を含む例外を投げる (分類する側が本文を書き写さないことを見る最悪の場合)
test::FunctionDistiller secret_failing_distiller(bool fail_bad) {
	return test::FunctionDistiller([fail_bad](const readers::SourceDocument& document) {
		if (fail_bad && std::get<std::string>(document.content).find(SECRET_BODY) != std::string::npos) {
			throw std::runtime_error("distillation blew up on: " + SECRET_BODY);
		}
		return test::cards(1);
	});
}

IngestOptions memory_only() {
	IngestOptions options;
	options.sources = std::vector<std::string>{ "memory" };
	return options;
}

IngestOptions memory_retry() {
	IngestOptions options = memory_only();
	options.retry_failed = true;
	return options;
}

struct Scenario {
	PgIngestHarness& h;
	std::unique_ptr<test::ScriptedReader> reader;
	test::FunctionDistiller distiller;
	test::FunctionResolver resolver{ [this](const std::string& source) -> readers::SourceReader* { return source == "memory" ? reader.get() : nullptr; } };
	std::unique_ptr<IngestService> service;

	Scenario(PgIngestHarness& harness, std::unique_ptr<test::ScriptedReader> scripted, bool fail_bad, IngestCompletionHook* hook = nullptr)
		: h(harness), reader(std::move(scripted)), distiller(secret_failing_distiller(fail_bad)) {
		service = h.service({ .distiller = distiller, .readers = resolver, .completion_hook = hook, .notifier = &h.notifier });
	}
	IngestRunRecord run(const IngestOptions& options) { return service->wait(service->start(options).id); }
};

}

GN_TEST("isolates a failing document, finishes completed-with-errors, and keeps processing") {
	PgIngestHarness h;
	Scenario s(h, two_document_reader(), true);
	const auto finished = s.run(memory_only());

	GN_CHECK_EQ(finished.status, std::string("completed-with-errors"));
	GN_CHECK_EQ(finished.totals.files_processed, std::int64_t{ 1 });
	GN_CHECK_EQ(finished.totals.cards_created, std::int64_t{ 1 });
	GN_CHECK_EQ(finished.failed_documents, std::int64_t{ 1 });
	GN_CHECK(!finished.error.has_value());
	//後ろの文書も処理する (run は止まらない)
	GN_CHECK(s.reader->read_locators() == (std::vector<std::string>{ "bad.md", "good.md" }));
	//cursor は失敗した文書を追い越して進む
	GN_CHECK(h.state.get("memory") == std::optional<readers::ReaderCursor>(test::cursor_at(2, "good.md")));
	const auto failed = h.logger.find("document-failed");
	GN_CHECK(failed && failed->source_ref == std::optional<std::string>("memory:bad.md") && failed->error_kind == std::optional<std::string>("processing-failed"));
	const auto completed = h.logger.find("run-completed-with-errors");
	GN_CHECK(completed && completed->reason == std::optional<std::string>("1 document(s) failed"));
}

GN_TEST("persists the failure without the document body and counts it as unresolved") {
	PgIngestHarness h;
	Scenario s(h, two_document_reader(), true);
	const auto run = s.run(memory_only());

	const auto unresolved = h.failures.list_unresolved({ "memory" });
	GN_CHECK_EQ(unresolved.size(), std::size_t{ 1 });
	GN_CHECK_EQ(unresolved[0].source, std::string("memory"));
	GN_CHECK_EQ(unresolved[0].locator, std::string("bad.md"));
	GN_CHECK_EQ(unresolved[0].mtime_ms, 1.0);
	GN_CHECK_EQ(unresolved[0].run_id, run.id);
	GN_CHECK_EQ(unresolved[0].error_kind, std::string("processing-failed"));
	GN_CHECK(!unresolved[0].resolved_at.has_value());
	GN_CHECK_EQ(s.service->unresolved_failures({ "memory" }), std::int64_t{ 1 });
	//本文を書き写さない: DB・ログ・警告のどこにも本文の断片が出ない
	GN_CHECK(unresolved[0].error_message.find(SECRET_BODY) == std::string::npos);
	GN_CHECK(h.logger.joined_lines().find(SECRET_BODY) == std::string::npos);
	GN_CHECK(h.warnings.joined().find(SECRET_BODY) == std::string::npos);
}

GN_TEST("notifies Concordia with a redacted payload on completed-with-errors") {
	PgIngestHarness h;
	Scenario s(h, two_document_reader(), true);
	const auto run = s.run(memory_only());

	const auto notifications = h.notifier.notifications();
	GN_CHECK_EQ(notifications.size(), std::size_t{ 1 });
	const auto& notification = notifications[0];
	GN_CHECK_EQ(notification.run_id, run.id);
	GN_CHECK_EQ(notification.status, std::string("completed-with-errors"));
	GN_CHECK(notification.sources == std::vector<std::string>{ "memory" });
	GN_CHECK_EQ(notification.failed_documents, std::int64_t{ 1 });
	GN_CHECK_EQ(notification.unresolved_failures, std::int64_t{ 1 });
	GN_CHECK(!notification.error.has_value());
	GN_CHECK(!notification.questions.has_value());
	GN_CHECK_EQ(notification.failures.size(), std::size_t{ 1 });
	GN_CHECK_EQ(notification.failures[0].locator, std::string("bad.md"));
	GN_CHECK_EQ(notification.failures[0].error_kind, std::string("processing-failed"));
	GN_CHECK_EQ(notification.failures[0].scope, std::string("document"));
	GN_CHECK(notification.failures[0].error_message.find(SECRET_BODY) == std::string::npos);
}

GN_TEST("does not notify when every document succeeds") {
	PgIngestHarness h;
	Scenario s(h, two_document_reader(), false);
	const auto finished = s.run(memory_only());
	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK_EQ(finished.failed_documents, std::int64_t{ 0 });
	GN_CHECK(h.notifier.notifications().empty());
}

GN_TEST("runs the completion hook and notifies when a clean run creates questions") {
	PgIngestHarness h;
	std::vector<std::string> statuses;
	test::FunctionHook hook([&](std::string_view status) {
		statuses.emplace_back(status);
		return IngestRunQuestions{ .created = 2, .open_count = 4 };
	});
	Scenario s(h, two_document_reader(), false, &hook);
	const auto finished = s.run(memory_only());

	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK(statuses == std::vector<std::string>{ "completed" });
	const auto notifications = h.notifier.notifications();
	GN_CHECK_EQ(notifications.size(), std::size_t{ 1 });
	GN_CHECK_EQ(notifications[0].status, std::string("completed"));
	GN_CHECK(notifications[0].questions == std::optional<IngestRunQuestions>(IngestRunQuestions{ .created = 2, .open_count = 4 }));
}

GN_TEST("keeps a clean run completed when its completion hook fails") {
	PgIngestHarness h;
	test::FunctionHook hook([](std::string_view) -> IngestRunQuestions { throw std::runtime_error("question backend unavailable"); });
	Scenario s(h, two_document_reader(), false, &hook);
	const auto finished = s.run(memory_only());

	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK(h.notifier.notifications().empty());
	GN_CHECK(h.warnings.any_contains("Ingest run " + finished.id + " question generation failed: question backend unavailable"));
}

GN_TEST("does not run the completion hook for a Tier 2-only run") {
	PgIngestHarness h;
	bool called = false;
	test::FunctionHook hook([&](std::string_view) {
		called = true;
		return IngestRunQuestions{};
	});
	test::ScriptedReader reader("claude-jsonl", 2);
	reader.list = [](const std::optional<readers::ReaderCursor>&, const readers::ListDocumentsOptions&) { return readers::SourceDocumentBatch{}; };
	test::FunctionDistiller distiller([](const readers::SourceDocument&) { return test::cards(1); });
	test::FunctionResolver resolver([&](const std::string&) -> readers::SourceReader* { return &reader; });
	auto service = h.service({ .distiller = distiller, .readers = resolver, .completion_hook = &hook });
	IngestOptions options;
	options.sources = std::vector<std::string>{ "claude-jsonl" };
	options.tier2 = true;
	GN_CHECK_EQ(service->wait(service->start(options).id).status, std::string("completed"));
	GN_CHECK(!called);
}

GN_TEST("isolates a listDocuments failure to its source and finishes completed-with-errors") {
	//Memoria #696: review の列挙の失敗が run 全体を落とし、ほかの source まで巻き込んでいた
	PgIngestHarness h;
	auto reader = two_document_reader();
	reader->list = [](const std::optional<readers::ReaderCursor>&, const readers::ListDocumentsOptions&) -> readers::SourceDocumentBatch {
		throw readers::SourceReaderError("memory", "cannot list source", { .locator = "project/latest.json" });
	};
	Scenario s(h, std::move(reader), false);
	const auto finished = s.run(memory_only());

	GN_CHECK_EQ(finished.status, std::string("completed-with-errors"));
	GN_CHECK(!finished.error.has_value());
	//文書の locator を組み直せないので ingest_failures には残さない
	GN_CHECK_EQ(h.failures.count_unresolved({ "memory" }), std::int64_t{ 0 });
	const auto failed = h.logger.find("source-failed");
	GN_CHECK(failed && failed->source == "memory");
	const auto notifications = h.notifier.notifications();
	GN_CHECK_EQ(notifications.size(), std::size_t{ 1 });
	GN_CHECK_EQ(notifications[0].failures.size(), std::size_t{ 1 });
	GN_CHECK_EQ(notifications[0].failures[0].locator, std::string("project/latest.json"));
	GN_CHECK_EQ(notifications[0].failures[0].error_kind, std::string("source-read-failed"));
	GN_CHECK_EQ(notifications[0].failures[0].scope, std::string("source"));
}

GN_TEST("surfaces a notification failure without overturning the ingest result") {
	PgIngestHarness h;
	h.notifier.fail_with = "Concordia unreachable";
	Scenario s(h, two_document_reader(), true);
	const auto finished = s.run(memory_only());

	GN_CHECK_EQ(finished.status, std::string("completed-with-errors"));
	GN_CHECK(h.warnings.any_contains("Concordia notification failed"));
	GN_CHECK(h.logger.find("notify-failed").has_value());
}

GN_TEST("re-processes unresolved failures with --retry-failed independent of the cursor") {
	PgIngestHarness h;
	{
		Scenario first(h, two_document_reader(), true);
		(void)first.run(memory_only());
	}
	GN_CHECK_EQ(h.failures.count_unresolved({ "memory" }), std::int64_t{ 1 });

	//cursor はもう good.md まで進んでいるが、retry は cursor を見ない
	Scenario retry(h, two_document_reader(), false);
	const auto finished = retry.run(memory_retry());

	GN_CHECK_EQ(retry.reader->list_calls(), 0);
	GN_CHECK(retry.reader->read_locators() == std::vector<std::string>{ "bad.md" });
	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK_EQ(finished.totals.files_processed, std::int64_t{ 1 });
	GN_CHECK_EQ(finished.failed_documents, std::int64_t{ 0 });
	//読めたので resolved_at が立つ
	GN_CHECK_EQ(h.failures.count_unresolved({ "memory" }), std::int64_t{ 0 });
	GN_CHECK(h.failures.list_unresolved({ "memory" }).empty());
	//cursor は retry では変わらない
	GN_CHECK(h.state.get("memory") == std::optional<readers::ReaderCursor>(test::cursor_at(2, "good.md")));
}

GN_TEST("keeps a still-failing document unresolved after --retry-failed") {
	PgIngestHarness h;
	{
		Scenario first(h, two_document_reader(), true);
		(void)first.run(memory_only());
	}
	Scenario retry(h, two_document_reader(), true);
	const auto finished = retry.run(memory_retry());

	GN_CHECK_EQ(finished.status, std::string("completed-with-errors"));
	const auto unresolved = h.failures.list_unresolved({ "memory" });
	GN_CHECK_EQ(unresolved.size(), std::size_t{ 1 });
	//失敗の記録は最新の run に付け替わる
	GN_CHECK_EQ(unresolved[0].run_id, finished.id);
}

GN_TEST("restores the reader-private nativeId when retrying (review / memoria descriptors)") {
	PgIngestHarness h;
	{
		Scenario first(h, native_id_reader(), true);
		(void)first.run(memory_only());
	}
	GN_CHECK(h.failures.list_unresolved({ "memory" }).at(0).native_id == std::optional<std::string>("manifests/2026-07-30.json"));

	Scenario retry(h, native_id_reader(), false);
	const auto finished = retry.run(memory_retry());

	//native_id を落とすと read_document が必ず source-read-failed で落ちる
	GN_CHECK(retry.reader->read_native_ids() == std::vector<std::optional<std::string>>{ "manifests/2026-07-30.json" });
	GN_CHECK_EQ(finished.status, std::string("completed"));
	GN_CHECK_EQ(h.failures.count_unresolved({ "memory" }), std::int64_t{ 0 });
}

GN_TEST("keeps isolating documents when the failure store and the log both break") {
	//記録する側が落ちても run 全体を落とさない (それでは隔離にならない)。握りつぶしでもない: 両方の失敗が警告に出る
	PgIngestHarness h;
	class BrokenFailures final : public IngestFailureStore {
	public:
		explicit BrokenFailures(IngestFailureStore& inner) : inner_(inner) {}
		void record(const IngestFailureInput&) override { throw std::runtime_error("ingest_failures insert rejected"); }
		void resolve(const std::string& source, const std::string& locator) override { inner_.resolve(source, locator); }
		std::vector<IngestFailureRecord> list_unresolved(const std::vector<std::string>& sources) override { return inner_.list_unresolved(sources); }
		std::int64_t count_unresolved(const std::vector<std::string>& sources) override { return inner_.count_unresolved(sources); }

	private:
		IngestFailureStore& inner_;
	} broken_failures(h.failures);
	test::MemoryLogger broken_logger;
	broken_logger.before_append = [](const IngestLogEntry& entry) {
		if (entry.event == "document-failed") throw std::runtime_error("log disk is full");
	};
	auto reader = two_document_reader();
	auto distiller = secret_failing_distiller(true);
	test::FunctionResolver resolver([&](const std::string& source) -> readers::SourceReader* { return source == "memory" ? reader.get() : nullptr; });
	auto service = h.service({ .distiller = distiller, .readers = resolver, .notifier = &h.notifier, .failures = &broken_failures, .logger = &broken_logger });

	const auto finished = service->wait(service->start(memory_only()).id);

	GN_CHECK_EQ(finished.status, std::string("completed-with-errors"));
	GN_CHECK_EQ(finished.totals.files_processed, std::int64_t{ 1 });
	GN_CHECK_EQ(finished.failed_documents, std::int64_t{ 1 });
	GN_CHECK(reader->read_locators() == (std::vector<std::string>{ "bad.md", "good.md" }));
	GN_CHECK(h.warnings.any_contains("Failed to persist ingest failure"));
	GN_CHECK(h.warnings.any_contains("Failed to write ingest document failure log"));
	GN_CHECK(h.warnings.joined().find(SECRET_BODY) == std::string::npos);
}

GN_TEST("isolates a listDocuments call that never settles instead of stalling the run forever") {
	PgIngestHarness h;
	test::Gate release;
	auto reader = two_document_reader();
	reader->list = [&](const std::optional<readers::ReaderCursor>&, const readers::ListDocumentsOptions&) {
		release.wait();
		return readers::SourceDocumentBatch{};
	};
	auto distiller = secret_failing_distiller(false);
	test::FunctionResolver resolver([&](const std::string& source) -> readers::SourceReader* { return source == "memory" ? reader.get() : nullptr; });
	auto service = h.service({ .distiller = distiller, .readers = resolver, .notifier = &h.notifier, .list_timeout = std::chrono::milliseconds(200) });
	const test::OpenOnExit release_on_exit(release);

	const auto finished = service->wait(service->start(memory_only()).id);

	GN_CHECK_EQ(finished.status, std::string("completed-with-errors"));
	GN_CHECK(!finished.error.has_value());
	const auto failed = h.logger.find("source-failed");
	GN_CHECK(failed && failed->error_kind == std::optional<std::string>("source-read-failed"));
	GN_CHECK(failed->reason == std::optional<std::string>("[memory] listDocuments timed out after 200ms"));
	const auto notifications = h.notifier.notifications();
	GN_CHECK(notifications.size() == 1 && notifications[0].failures.size() == 1 && notifications[0].failures[0].error_kind == "source-read-failed");
}

GN_TEST("isolates a readDocument call that never settles as a document-level failure") {
	PgIngestHarness h;
	test::Gate release;
	auto reader = two_document_reader();
	reader->read = [&](const readers::SourceDocumentDescriptor& descriptor) {
		release.wait();
		return test::document_of(descriptor, "late");
	};
	auto distiller = secret_failing_distiller(false);
	test::FunctionResolver resolver([&](const std::string& source) -> readers::SourceReader* { return source == "memory" ? reader.get() : nullptr; });
	auto service = h.service({ .distiller = distiller, .readers = resolver, .notifier = &h.notifier, .read_timeout = std::chrono::milliseconds(200) });
	const test::OpenOnExit release_on_exit(release);

	const auto finished = service->wait(service->start(memory_only()).id);

	GN_CHECK_EQ(finished.status, std::string("completed-with-errors"));
	GN_CHECK_EQ(finished.failed_documents, std::int64_t{ 2 });
	GN_CHECK_EQ(h.failures.list_unresolved({ "memory" }).size(), std::size_t{ 2 });
	std::vector<std::optional<std::string>> reasons;
	for (const auto& entry : h.logger.entries()) {
		if (entry.event == "document-failed") {
			GN_CHECK(entry.error_kind == std::optional<std::string>("source-read-failed"));
			reasons.push_back(entry.reason);
		}
	}
	GN_CHECK_EQ(reasons.size(), std::size_t{ 2 });
	GN_CHECK(reasons[0] == std::optional<std::string>("[memory] readDocument timed out after 200ms"));
	GN_CHECK(reasons[1] == std::optional<std::string>("[memory] readDocument skipped: an earlier reader call that timed out has not returned yet"));
	//詰まった呼び出しは 1 本だけ (2 件目はリーダへ渡していない)
	GN_CHECK(reader->read_locators() == std::vector<std::string>{ "bad.md" });
}

GN_TEST("rejects retryFailed combined with budgetFiles") {
	PgIngestHarness h;
	Scenario s(h, two_document_reader(), false);
	IngestOptions options = memory_retry();
	options.budget_files = 5;
	GN_CHECK_THROWS_WITH(s.service->start(options), IngestValidationError, "retryFailed does not accept budgetFiles");
}

GN_TEST_MAIN()
