// Domain: notification
//test/ingest/concordia-run-notifier.test.ts の移植
#include <string>
#include <vector>

#include "check.hpp"
#include "config/errors.hpp"
#include "ingest/concordia_run_notifier.hpp"
#include "json/parse.hpp"
#include "text/js_string.hpp"

using namespace gn::ingest;

namespace {

IngestRunNotification notification() {
	return {
		.run_id = "run-1",
		.status = "completed-with-errors",
		.sources = { "memory", "review" },
		.failed_documents = 1,
		.unresolved_failures = 2,
		.failures = { { .source = "memory", .locator = "notes/decision.md", .error_kind = "source-read-failed", .error_message = "[memory] cannot read source" } },
		.error = std::nullopt,
		.questions = std::nullopt,
	};
}

bool contains(const std::string& text, const std::string& needle) { return text.find(needle) != std::string::npos; }

ConcordiaRunNotifier notifier_with(gn::net::Fetch fetch) { return ConcordiaRunNotifier({ .base_url = "http://127.0.0.1:14500", .fetch = std::move(fetch) }); }

}

GN_TEST("posts the run outcome to the Concordia chat endpoint") {
	std::vector<std::string> urls;
	std::vector<std::string> bodies;
	auto notifier = notifier_with([&](const std::string& url, const portus::FetchRequest& request) {
		urls.push_back(url);
		bodies.push_back(request.body);
		portus::FetchResponse response;
		response.status = 200;
		response.body = R"({"message":{"id":1}})";
		return response;
	});

	notifier.notify_run_outcome(notification());

	GN_CHECK_EQ(urls.size(), std::size_t{ 1 });
	GN_CHECK_EQ(urls[0], std::string("http://127.0.0.1:14500/v1/chat"));
	const gn::json::Value body = gn::json::parse(bodies[0]);
	GN_CHECK_EQ(body.find("channel")->as_string(), std::string("報告"));
	GN_CHECK_EQ(body.find("author_label")->as_string(), std::string("Genius"));
	GN_CHECK(body.find("session_id")->is_null());
	const std::string text = body.find("text")->as_string();
	GN_CHECK(contains(text, "run-1"));
	GN_CHECK(contains(text, "completed-with-errors"));
	GN_CHECK(contains(text, "memory:notes/decision.md"));
	GN_CHECK(contains(text, "--retry-failed"));
	GN_CHECK(gn::text::utf16_length(text) <= 2000);
}

GN_TEST("sends the run outcome to the one-way notice endpoint when Concordia gave a client token") {
	std::vector<portus::FetchRequest> requests;
	std::vector<std::string> urls;
	int status = 202;
	ConcordiaRunNotifier notifier({ .base_url = "http://127.0.0.1:14500", .fetch = [&](const std::string& url, const portus::FetchRequest& request) {
		urls.push_back(url);
		requests.push_back(request);
		portus::FetchResponse response;
		response.status = status;
		return response;
	}, .client_token = "test-token" });
	auto many = notification();
	many.failures.assign(5, { .source = "memory", .locator = std::string(500, 'd'), .error_kind = "processing-failed", .error_message = std::string(300, 'x') });

	notifier.notify_run_outcome(many);

	GN_CHECK_EQ(urls.size(), std::size_t{ 1 });
	GN_CHECK_EQ(urls[0], std::string("http://127.0.0.1:14500/v1/notices"));
	bool authenticated = false;
	for (const auto& [name, value] : requests[0].headers) authenticated = authenticated || (name == "x-concordia-client-token" && value == "test-token");
	GN_CHECK(authenticated);
	const gn::json::Value body = gn::json::parse(requests[0].body);
	GN_CHECK(body.find("channel") == nullptr);
	GN_CHECK_EQ(body.find("notice_id")->as_string(), std::string("ingest-run:run-1"));
	const std::string text = body.find("text")->as_string();
	GN_CHECK_EQ(gn::text::utf16_length(text), std::size_t{ 1800 });
	GN_CHECK(contains(text, "--retry-failed"));

	status = 401;
	GN_CHECK_THROWS_WITH(notifier.notify_run_outcome(notification()), ConcordiaNotifyError, "HTTP 401");
}

GN_TEST("keeps the text within the Concordia limit and caps failure detail lines") {
	std::vector<IngestRunNotificationFailure> failures;
	for (int index = 0; index < 40; ++index) {
		failures.push_back({ .source = "memory", .locator = "deep/path/document-" + std::to_string(index) + ".md", .error_kind = "processing-failed",
			.error_message = std::string(300, 'x') });
	}
	auto many = notification();
	many.failures = failures;
	many.failed_documents = 40;
	const std::string text = format_notification_text(many);
	GN_CHECK(gn::text::utf16_length(text) <= 2000);
	GN_CHECK(contains(text, "… and 35 more"));

	//明細が長くても、実際に叩ける再処理のコマンドは切り詰めで落ちない
	auto long_locators = many;
	for (std::size_t index = 0; index < long_locators.failures.size(); ++index) {
		std::string locator;
		for (int i = 0; i < 120; ++i) locator += "deep/";
		long_locators.failures[index].locator = locator + "document-" + std::to_string(index) + ".md";
	}
	const std::string long_text = format_notification_text(long_locators);
	GN_CHECK(gn::text::utf16_length(long_text) <= 2000);
	GN_CHECK(contains(long_text, "--retry-failed"));
	GN_CHECK(long_text.ends_with("…"));
}

GN_TEST("suggests a retry command that the CLI actually accepts") {
	auto clean = notification();
	clean.status = "completed";
	clean.failed_documents = 0;
	clean.unresolved_failures = 0;
	clean.failures = {};
	clean.questions = IngestRunQuestions{ .created = 2, .open_count = 4 };
	const std::string clean_text = format_notification_text(clean);
	GN_CHECK(contains(clean_text, "questions: 2 generated (open: 4)"));
	GN_CHECK(!contains(clean_text, "retry:"));

	//失敗した文書の source だけを載せる (失敗の無い source を読み直させない)
	GN_CHECK(contains(format_notification_text(notification()), "--sources memory --retry-failed"));

	//Tier 2 の source は --tier2 が無いと CLI の検証で落ちる
	auto tier_two = notification();
	tier_two.sources = { "claude-jsonl" };
	tier_two.failures = { { .source = "claude-jsonl", .locator = "project/session.jsonl", .error_kind = "processing-failed", .error_message = "Error" } };
	GN_CHECK(contains(format_notification_text(tier_two), "--sources claude-jsonl --tier2 --retry-failed"));

	//文書ごとの隔離が無い run 全体の失敗では --retry-failed は空振りする
	auto run_level = notification();
	run_level.status = "failed";
	run_level.sources = { "memory" };
	run_level.failures = {};
	run_level.failed_documents = 0;
	run_level.error = "Ingest failed: source-read-failed; source=memory";
	const std::string run_level_text = format_notification_text(run_level);
	GN_CHECK(contains(run_level_text, "--sources memory"));
	GN_CHECK(!contains(run_level_text, "--retry-failed"));
	GN_CHECK(contains(run_level_text, "run error: Ingest failed: source-read-failed; source=memory"));

	//source ごとの失敗 (list_documents) は ingest_failures に記録されないので --retry-failed では拾えない。普通の再実行を案内する
	auto source_level = notification();
	source_level.failures = { { .source = "review", .locator = "<listDocuments>", .error_kind = "source-read-failed",
		.error_message = "[review] cannot read latest.json", .scope = "source" } };
	const std::string source_level_text = format_notification_text(source_level);
	GN_CHECK(contains(source_level_text, "--sources review"));
	GN_CHECK(!contains(source_level_text, "--retry-failed"));

	//文書ごとと source ごとが混ざった run は両方の再処理を案内する
	auto mixed = notification();
	mixed.failures = {
		{ .source = "memory", .locator = "notes/decision.md", .error_kind = "processing-failed", .error_message = "Error", .scope = "document" },
		{ .source = "review", .locator = "<listDocuments>", .error_kind = "source-read-failed", .error_message = "[review] cannot read latest.json", .scope = "source" },
	};
	const std::string mixed_text = format_notification_text(mixed);
	GN_CHECK(contains(mixed_text, "--sources memory --retry-failed"));
	GN_CHECK(contains(mixed_text, "--sources review\n"));

	//run 全体の Tier 2 の失敗でも budget は付けない (未指定 = 上限なし。spec/feature/operations.md §6)
	auto tier_two_run_level = run_level;
	tier_two_run_level.sources = { "claude-jsonl" };
	tier_two_run_level.error = "Ingest failed: source-read-failed; source=claude-jsonl";
	const std::string tier_two_run_level_text = format_notification_text(tier_two_run_level);
	GN_CHECK(contains(tier_two_run_level_text, "--sources claude-jsonl --tier2"));
	GN_CHECK(!contains(tier_two_run_level_text, "--budget-files"));
}

GN_TEST("fails fast on an unreachable endpoint and on a rejected response") {
	auto unreachable = notifier_with([](const std::string&, const portus::FetchRequest&) -> portus::FetchResponse { throw portus::FetchError("ECONNREFUSED"); });
	GN_CHECK_THROWS_WITH(unreachable.notify_run_outcome(notification()), ConcordiaNotifyError, "failed to reach /v1/chat");

	auto rejected = notifier_with([](const std::string&, const portus::FetchRequest&) {
		portus::FetchResponse response;
		response.status = 400;
		response.body = R"({"error":"bad"})";
		return response;
	});
	GN_CHECK_THROWS_WITH(rejected.notify_run_outcome(notification()), ConcordiaNotifyError, "HTTP 400");
}

GN_TEST("rejects a non-loopback Concordia base URL at construction") {
	GN_CHECK_THROWS_WITH(ConcordiaRunNotifier({ .base_url = "https://concordia.invalid", .fetch = {} }), gn::config::ConfigError, "loopback");
}

//C++ 版で足したケース: 文面の全体 (Node 版の formatNotificationText と同じ綴り)
GN_TEST("formats the whole notification in the Node layout with the C++ command") {
	GN_CHECK_EQ(format_notification_text(notification()),
		std::string("[genius] ingest run run-1 finished: completed-with-errors\n"
					"sources: memory, review\n"
					"failed documents: 1 (unresolved total: 2)\n"
					"retry: genius ingest --sources memory --retry-failed\n"
					"- memory:notes/decision.md — source-read-failed: [memory] cannot read source"));
}

GN_TEST_MAIN()
