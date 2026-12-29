// Domain: service-link
//ingest.run を、本物の接続と本物の IngestService (PostgreSQL) で通す (spec/interface/ingest.md「受け入れケース」)
#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "api/fake_services.hpp"
#include "check.hpp"
#include "ingest/pg_ingest_harness.hpp"
#include "readers/batch.hpp"
#include "readers/reader_error.hpp"
#include "wire/contract.hpp"
#include "wire/fake_cernere.hpp"
#include "wire/link_host.hpp"

using namespace gn;
using portus::Json;

namespace {

constexpr auto INGEST = static_cast<std::uint16_t>(wire::OperationNumber::ingest_run);

int number(wire::ErrorCode value) { return static_cast<int>(value); }

//cursor より新しい文書を古い順に返す
std::unique_ptr<test::ScriptedReader> reader_of(const std::string& source, int documents) {
	auto reader = std::make_unique<test::ScriptedReader>(source, 1);
	reader->list = [source, documents](const std::optional<readers::ReaderCursor>& cursor, const readers::ListDocumentsOptions&) {
		std::vector<readers::SourceDocumentDescriptor> all;
		for (int i = 1; i <= documents; ++i) all.push_back(test::descriptor_of(source, 1, std::to_string(i) + ".md", i));
		return readers::create_tier_one_batch(source, std::move(all), cursor);
	};
	reader->read = [](const readers::SourceDocumentDescriptor& descriptor) { return test::document_of(descriptor, "body"); };
	return reader;
}

class QuestionsHook final : public ingest::IngestCompletionHook {
public:
	bool broken = false;
	int runs = 0;
	ingest::IngestRunQuestions on_run_completed(std::string_view, ingest::IngestRunFollower* follower) override {
		++runs;
		follower->after_started(ingest::IngestAfterStep::questions);
		if (broken) {
			follower->after_failed(ingest::IngestAfterStep::questions, ingest::AFTER_GENERATION_UNAVAILABLE);
			throw std::runtime_error("no model");
		}
		follower->after_done(ingest::IngestAfterStep::questions, { .a = 2, .b = 1 });
		return { .created = 2, .open_count = 2 };
	}
};

struct Fixture {
	test::PgIngestHarness h;
	std::map<std::string, std::unique_ptr<test::ScriptedReader>> readers;
	std::function<void(const readers::SourceDocument&)> on_document = [](const readers::SourceDocument&) {};
	std::atomic<int> distilled{ 0 };
	test::FunctionResolver resolver{ [this](const std::string& source) -> readers::SourceReader* {
		const auto found = readers.find(source);
		return found == readers.end() ? nullptr : found->second.get();
	} };
	test::FunctionDistiller distiller{ [this](const readers::SourceDocument& document) {
		on_document(document);
		++distilled;
		return test::cards(1);
	} };
	QuestionsHook hook;
	test::FakeApi fake;
	api::ApiServices services = fake.services();
	const test::ThrowawayKey key;
	test::FakeCernere cernere{ key.fingerprint() };
	const std::string local_name = test::unique_name("genius");
	const test::Caller concordia{ "concordia", key.fingerprint(), local_name };
	std::unique_ptr<ingest::IngestService> ingest;
	std::unique_ptr<wire::LinkHost> link;

	Fixture() { cernere.allow("concordia", concordia.key.fingerprint()); }

	void open() {
		link.reset();
		if (!ingest) ingest = h.service({ .distiller = distiller, .readers = resolver, .completion_hook = &hook, .notifier = &h.notifier });
		link = std::make_unique<wire::LinkHost>(wire::LinkHostOptions{
			.config = { .private_key_pem = key.pem(),
				.cernere_keys = { cernere.fingerprint() },
				.cernere_url = "",
				.client_id = cernere.client_id,
				.client_secret = cernere.client_secret },
			.pool = *h.pool,
			.services = services,
			.ingest = { .check = [this](const ingest::IngestOptions& options) { ingest->check(options); },
				.start = [this](const ingest::IngestOptions& options, ingest::IngestFollow follow) { return ingest->start(options, std::move(follow)); } },
			.log = h.warnings.sink(),
			.local_name = local_name,
			.cernere_local_name = cernere.local_name,
		});
	}
	std::string auth(const test::Caller& from) const { return cernere.token(from.service, "genius", from.key.fingerprint()); }
	Json run(const std::string& chain, const std::vector<std::string>& sources, const std::function<bool(const portus::ChainCall&)>& progress = {}) const {
		Json::Array names(sources.begin(), sources.end());
		return run_with(chain, Json::object({ { "sources", std::move(names) } }), progress);
	}
	Json run_with(const std::string& chain, Json params, const std::function<bool(const portus::ChainCall&)>& progress = {}) const {
		//登録が genius に届くまでは、つながらない。ChainClient が送り直す
		return concordia.follow(INGEST, std::move(params), chain, [this] { return auth(concordia); }, progress);
	}
};

std::string unit(const Json& outcome, const std::string& path) {
	const Json* found = outcome.at("units").find(path);
	return found == nullptr ? "(none)" : found->as_string();
}

}

GN_TEST("新しい文書が無ければ、後処理までをすべて 0 で終える") {
	Fixture f;
	f.readers["memory"] = reader_of("memory", 0);
	f.open();
	const Json outcome = f.run("c-1", { "memory" });
	GN_CHECK_EQ(outcome.at("state").as_string(), std::string("succeeded"));
	const Json& data = outcome.at("data");
	for (const char* name : { "documents", "cards", "merged", "skipped", "failed", "remaining", "unresolvedFailures" }) GN_CHECK_EQ(data.at(name).as_number(), 0.0);
	GN_CHECK(data.at("sourceFailures").items().empty());
	GN_CHECK_EQ(data.at("runId").as_string(), std::string("run-1"));
	GN_CHECK_EQ(unit(outcome, "source:memory/list"), std::string("succeeded none"));
	GN_CHECK_EQ(unit(outcome, "source:memory/cursor"), std::string("succeeded none"));
	GN_CHECK_EQ(unit(outcome, "source:memory/documents:1"), std::string("(none)"));
	GN_CHECK_EQ(unit(outcome, "elegantia"), std::string("succeeded none"));
	GN_CHECK_EQ(unit(outcome, "questions"), std::string("succeeded committed"));
	GN_CHECK_EQ(outcome.at("results").at("questions").at("created").as_number(), 2.0);
	GN_CHECK_EQ(unit(outcome, "housekeeping"), std::string("succeeded none"));
	//結果は頼んだ側に届いているので、質問ができても Concordia へは知らせない
	GN_CHECK(f.h.notifier.notifications().empty());
}

GN_TEST("100 文書は 24 以下の束に分かれ、同じ要求を出し直しても、再起動しても、二度は取り込まない") {
	Fixture f;
	f.readers["memory"] = reader_of("memory", 100);
	f.readers["review"] = reader_of("review", 3);
	f.open();
	//1 秒を超えさせて、途中の件数が届くのを見る
	f.on_document = [](const readers::SourceDocument&) { std::this_thread::sleep_for(std::chrono::milliseconds(15)); };
	std::atomic<int> seen{ 0 };
	const Json outcome = f.run("c-1", { "memory", "review" }, [&](const portus::ChainCall&) { ++seen; return true; });
	GN_CHECK_EQ(outcome.at("state").as_string(), std::string("succeeded"));
	GN_CHECK(seen > 1);
	GN_CHECK_EQ(outcome.at("data").at("documents").as_number(), 103.0);
	GN_CHECK_EQ(outcome.at("data").at("cards").as_number(), 103.0);
	GN_CHECK_EQ(outcome.at("results").at("source:memory").at("documents").as_number(), 100.0);
	GN_CHECK_EQ(outcome.at("results").at("source:memory/documents:1").at("documents").as_number(), 5.0);
	GN_CHECK_EQ(unit(outcome, "source:memory/documents:20"), std::string("succeeded committed"));
	GN_CHECK_EQ(unit(outcome, "source:memory/documents:21"), std::string("(none)"));
	GN_CHECK_EQ(unit(outcome, "source:memory/cursor"), std::string("succeeded committed"));
	GN_CHECK(f.run("c-1", { "memory", "review" }) == outcome);
	f.open();
	GN_CHECK(f.run("c-1", { "memory", "review" }) == outcome);
	GN_CHECK_EQ(f.distilled.load(), 103);
	const auto record = f.h.runs.get("run-1");
	GN_CHECK_EQ(record->status, std::string("completed"));
	GN_CHECK_EQ(record->totals.cards_created, std::int64_t{ 103 });
}

GN_TEST("失敗は、文書ならその束の件数に、ソースならそのソースに留まり、質問づくりが落ちても取り込みは成功する") {
	Fixture f;
	f.readers["memory"] = reader_of("memory", 2);
	f.readers["review"] = reader_of("review", 1);
	f.readers["review"]->list = [](const auto&, const auto&) -> readers::SourceDocumentBatch { throw readers::SourceReaderError("review", "cannot open /home/someone/review"); };
	f.on_document = [](const readers::SourceDocument& document) {
		if (document.descriptor.locator == "2.md") throw std::runtime_error("the model fell over");
	};
	f.hook.broken = true;
	f.open();
	const Json outcome = f.run("c-1", { "memory", "review" });
	GN_CHECK_EQ(outcome.at("state").as_string(), std::string("succeeded"));
	const Json& data = outcome.at("data");
	GN_CHECK_EQ(data.at("failed").as_number(), 1.0);
	GN_CHECK_EQ(data.at("unresolvedFailures").as_number(), 1.0);
	GN_CHECK_EQ(data.at("sourceFailures").items().size(), std::size_t{ 1 });
	GN_CHECK_EQ(data.at("sourceFailures").items().at(0).at("source").as_string(), std::string("review"));
	GN_CHECK_EQ(data.at("sourceFailures").items().at(0).at("kind").as_string(), std::string("source-unreachable"));
	GN_CHECK_EQ(unit(outcome, "source:memory/documents:2"), std::string("succeeded committed"));
	GN_CHECK_EQ(unit(outcome, "source:review/list"), std::string("failed source-unreachable none"));
	GN_CHECK(unit(outcome, "source:review").starts_with("failed "));
	GN_CHECK_EQ(unit(outcome, "questions"), std::string("failed generation-unavailable unknown"));
	GN_CHECK(!outcome.dump().contains("someone"));

	f.on_document = [](const readers::SourceDocument&) {};
	const Json again = f.run_with("c-2", Json::object({ { "sources", Json::array({ "memory" }) }, { "retryFailed", true } }));
	GN_CHECK_EQ(again.at("data").at("cards").as_number(), 1.0);
	GN_CHECK_EQ(again.at("data").at("unresolvedFailures").as_number(), 0.0);
	GN_CHECK_EQ(unit(again, "source:memory/cursor"), std::string("(none)"));

	const Json none = f.run("c-3", { "review" });
	GN_CHECK_EQ(none.at("state").as_string(), std::string("failed"));
	GN_CHECK(unit(none, "ingest-run").starts_with("failed all-sources-failed"));
}

GN_TEST("取り消すと次の文書を始めず、作ったカードは残り、カーソルは進まない") {
	Fixture f;
	f.readers["memory"] = reader_of("memory", 50);
	test::Gate gate;
	f.on_document = [&](const readers::SourceDocument& document) {
		if (document.descriptor.locator == "4.md") gate.wait();
	};
	f.open();
	const test::OpenOnExit open(gate);
	std::atomic<bool> asked{ false };
	std::future<Json> running = std::async(std::launch::async, [&] {
		return f.run("c-1", { "memory" }, [&](const portus::ChainCall& call) {
			if (!call.data() || call.data()->at("documents").as_number() < 3) return true;
			asked = true;
			return false;
		});
	});
	test::wait_until([&] { return f.distilled == 3; });
	//同じソースの取り込みが動いている間は、ほかの要求を断る
	GN_CHECK_EQ(static_cast<int>(f.run("c-2", { "memory" }).at("code").as_number()), number(wire::ErrorCode::ingest_busy));
	test::wait_until([&] { return asked.load(); });
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
	gate.open();
	const Json outcome = running.get();
	GN_CHECK_EQ(outcome.at("state").as_string(), std::string("cancelled"));
	GN_CHECK_EQ(outcome.at("data").at("documents").as_number(), 4.0);
	GN_CHECK_EQ(unit(outcome, "questions"), std::string("skipped"));
	GN_CHECK_EQ(f.hook.runs, 0);
	GN_CHECK(!f.h.state.get("memory").has_value());
	GN_CHECK_EQ(*f.h.runs.get("run-1")->error, std::string("Ingest failed: cancelled"));
	GN_CHECK(f.h.notifier.notifications().empty());
}

GN_TEST("止めると、読み終えた所までカーソルを進めて残りの数を返し、次の実行が続きを読む") {
	Fixture f;
	f.readers["memory"] = reader_of("memory", 30);
	test::Gate gate;
	std::atomic<bool> seventh{ false };
	f.on_document = [&](const readers::SourceDocument& document) {
		if (document.descriptor.locator != "7.md") return;
		seventh = true;
		gate.wait();
	};
	f.open();
	const test::OpenOnExit open(gate);
	std::future<Json> running = std::async(std::launch::async, [&] { return f.run("c-1", { "memory" }); });
	test::wait_until([&] { return seventh.load(); });
	std::future<void> stopping = std::async(std::launch::async, [&] { f.link->stop(); });
	//接続が閉じるのを待つ時間 (1 秒) を過ぎさせて、終わりを再起動の後に読み直させる
	std::this_thread::sleep_for(std::chrono::milliseconds(1'300));
	gate.open();
	stopping.get();
	f.open();
	const Json first = running.get();
	GN_CHECK_EQ(first.at("state").as_string(), std::string("succeeded"));
	GN_CHECK_EQ(first.at("data").at("documents").as_number(), 7.0);
	GN_CHECK_EQ(first.at("data").at("remaining").as_number(), 23.0);
	const Json second = f.run("c-2", { "memory" });
	GN_CHECK_EQ(second.at("data").at("documents").as_number(), 23.0);
	GN_CHECK_EQ(second.at("data").at("remaining").as_number(), 0.0);
	GN_CHECK_EQ(f.distilled.load(), 30);
}

GN_TEST("頼み方の誤り、設定の無いソース、使う相手でないサービスを、始める前に断る") {
	Fixture f;
	f.readers["memory"] = reader_of("memory", 0);
	const test::Caller memoria("memoria", f.key.fingerprint(), f.local_name);
	f.cernere.allow("memoria", memoria.key.fingerprint());
	f.open();
	const auto code = [&](const std::string& chain, Json params) { return static_cast<int>(f.run_with(chain, std::move(params)).at("code").as_number()); };
	GN_CHECK_EQ(code("c-1", Json::object({ { "sources", Json::array({ "nowhere" }) } })), number(wire::ErrorCode::invalid_argument));
	GN_CHECK_EQ(code("c-2", Json::object({ { "budgetFiles", 3 } })), number(wire::ErrorCode::invalid_argument));
	GN_CHECK_EQ(code("c-3", Json::object({ { "extra", 1 } })), number(wire::ErrorCode::invalid_argument));
	GN_CHECK_EQ(code("c-4", Json::object({ { "sources", Json::array({ "memoria" }) } })), number(wire::ErrorCode::source_not_configured));
	const Json other = memoria.follow(INGEST, Json::object({ { "sources", Json::array({ "memory" }) } }), "c-5", [&] { return f.auth(memoria); });
	GN_CHECK_EQ(static_cast<int>(other.at("code").as_number()), number(wire::ErrorCode::forbidden));
	GN_CHECK(!f.h.runs.get("run-1").has_value());

	const Json allowed = f.run_with("c-6", Json::object({ { "sources", Json::array({ "memory", "memoria" }) }, { "allowMissing", true } }));
	GN_CHECK_EQ(allowed.at("state").as_string(), std::string("succeeded"));
	GN_CHECK_EQ(unit(allowed, "source:memoria"), std::string("failed source-missing none"));
	GN_CHECK(allowed.at("data").at("sourceFailures").items().empty());
}

GN_TEST_MAIN()
