// Domain: notification
#include "ingest/concordia_run_notifier.hpp"

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

#include "config/loopback_url.hpp"
#include "config/types.hpp"
#include "json/stringify.hpp"
#include "text/js_string.hpp"

namespace gn::ingest {
namespace {

constexpr std::string_view CHAT_PATH = "/v1/chat";
constexpr std::string_view NOTICES_PATH = "/v1/notices";
constexpr const char* CLIENT_TOKEN_HEADER = "x-concordia-client-token";
//本文に載せる失敗の明細の上限。残りは件数だけを知らせる
constexpr std::size_t MAX_FAILURE_LINES = 5;
constexpr std::size_t MAX_FAILURE_MESSAGE_LENGTH = 120;
//Node 版は待ちの上限を持たない (fetch に signal を渡さない)。Portus は上限が要るので、loopback の Concordia に十分な長さを置く
constexpr int POST_TIMEOUT_MS = 10'000;
//再処理のコマンド。C++ 版は 1 つの実行ファイル genius のサブコマンド (spec/plan/cpp-port.md の cli の行)
constexpr std::string_view RETRY_COMMAND = "retry: genius ingest";

std::string truncate_to(const std::string& text, std::size_t maximum) {
	if (text::utf16_length(text) <= maximum) return text;
	return text::js_slice_utf16(text, maximum - 1) + "…";
}

std::string join(const std::vector<std::string>& values, std::string_view separator) {
	std::string joined;
	for (std::size_t i = 0; i < values.size(); ++i) {
		if (i > 0) joined += separator;
		joined += values[i];
	}
	return joined;
}

//失敗の source を、最初に出た順に重ねずに集める
std::vector<std::string> failed_sources(const IngestRunNotification& notification, const std::function<bool(std::string_view scope)>& matches) {
	std::vector<std::string> sources;
	for (const IngestRunNotificationFailure& failure : notification.failures) {
		if (!matches(failure.scope)) continue;
		if (std::find(sources.begin(), sources.end(), failure.source) == sources.end()) sources.push_back(failure.source);
	}
	return sources;
}

std::string retry_command(const std::vector<std::string>& sources, bool retry_failed) {
	const bool tier_two = std::any_of(sources.begin(), sources.end(), [](const std::string& source) {
		return std::find(config::TIER_TWO_SOURCES.begin(), config::TIER_TWO_SOURCES.end(), source) != config::TIER_TWO_SOURCES.end();
	});
	std::string command = std::string(RETRY_COMMAND) + " --sources " + join(sources, ",");
	//Tier 2 の source は --tier2 が無いと CLI / API の検証で落ちる。budget は指定しない = 上限なしなので付けない: ここで
	//--budget-files を足すと、読み直しのつもりのコマンドが黙って途中までしか読まなくなる (spec/feature/operations.md §6)
	if (tier_two) command += " --tier2";
	if (retry_failed) command += " --retry-failed";
	return command;
}

//通知を受けた LLM がそのまま走らせられる再処理のコマンド (spec §4 の LLM フォールバック)。--retry-failed は ingest_failures を
//入力にするので、そこに記録された文書ごとの失敗にだけ付ける。source ごとの失敗 (list_documents) と run 全体の失敗は
//ingest_failures に無いので、普通の再実行を案内する (--retry-failed を付けると空振りする)。両方あれば 2 行出す
std::vector<std::string> retry_hints(const IngestRunNotification& notification) {
	if (notification.status == "completed") return {};
	const auto isolated = failed_sources(notification, [](std::string_view scope) { return scope != FAILURE_SCOPE_SOURCE; });
	const auto source_level = failed_sources(notification, [](std::string_view scope) { return scope == FAILURE_SCOPE_SOURCE; });
	if (isolated.empty() && source_level.empty()) return { retry_command(notification.sources, false) };
	std::vector<std::string> hints;
	if (!isolated.empty()) hints.push_back(retry_command(isolated, true));
	if (!source_level.empty()) hints.push_back(retry_command(source_level, false));
	return hints;
}

}

ConcordiaRunNotifier::ConcordiaRunNotifier(ConcordiaRunNotifierOptions options)
	//new URL("/v1/chat", baseUrl) は baseUrl のパスを捨てて origin に付ける
	: origin_(config::assert_loopback_http_url(options.base_url, "notify.concordiaBaseUrl").origin()), fetch_(net::or_default(std::move(options.fetch))),
	  client_token_(std::move(options.client_token)) {}

void ConcordiaRunNotifier::notify_run_outcome(const IngestRunNotification& notification) {
	json::Value body = json::Value::object();
	if (!client_token_.empty()) {
		//run の終わりは 1 度だけなので、run id がそのまま二重よけになる
		body.set("notice_id", "ingest-run:" + notification.run_id);
		body.set("text", format_notification_text(notification, MAX_NOTICE_TEXT_LENGTH));
		post(NOTICES_PATH, body);
		return;
	}
	body.set("channel", "報告");
	body.set("author_label", "Genius");
	body.set("session_id", json::Value());
	body.set("text", format_notification_text(notification));
	post(CHAT_PATH, body);
}

void ConcordiaRunNotifier::post(std::string_view path, const json::Value& body) {
	portus::FetchRequest request;
	request.method = "POST";
	request.headers.push_back({ "content-type", "application/json" });
	if (!client_token_.empty()) request.headers.push_back({ CLIENT_TOKEN_HEADER, client_token_ });
	request.body = json::stringify(body);
	request.timeout_ms = POST_TIMEOUT_MS;
	//return_redirects は既定の false: 3xx は FetchError (Node 版の redirect: "error" と同じく届かない扱い)
	portus::FetchResponse response;
	try {
		response = fetch_(origin_ + std::string(path), request);
	} catch (const std::exception&) {
		throw ConcordiaNotifyError("Concordia notification failed to reach " + std::string(path));
	}
	if (!response.ok()) throw ConcordiaNotifyError("Concordia notification was rejected with HTTP " + std::to_string(response.status));
}

std::string format_notification_text(const IngestRunNotification& notification, std::size_t maximum) {
	std::vector<std::string> lines{
		"[genius] ingest run " + notification.run_id + " finished: " + notification.status,
		"sources: " + join(notification.sources, ", "),
		"failed documents: " + std::to_string(notification.failed_documents) + " (unresolved total: " + std::to_string(notification.unresolved_failures) + ")",
	};
	if (notification.error.has_value()) lines.push_back("run error: " + *notification.error);
	//質問の生成の結果は 1 行だけ足す (spec/feature/active-questioning.md §5)。失敗の明細より前に置いて、切り詰めで落ちないようにする
	//@implements SPEC-GENIUS-ACTIVE-QUESTION-INGEST
	if (notification.questions.has_value()) {
		lines.push_back("questions: " + std::to_string(notification.questions->created) + " generated (open: " + std::to_string(notification.questions->open_count) + ")");
	}
	//再処理のコマンドは通知の実用の部分なので、明細の行より前に置いて切り詰めで落ちないようにする
	for (std::string& hint : retry_hints(notification)) lines.push_back(std::move(hint));
	const std::size_t shown = std::min(notification.failures.size(), MAX_FAILURE_LINES);
	for (std::size_t i = 0; i < shown; ++i) {
		const IngestRunNotificationFailure& failure = notification.failures[i];
		lines.push_back("- " + failure.source + ":" + failure.locator + " — " + failure.error_kind + ": " + truncate_to(failure.error_message, MAX_FAILURE_MESSAGE_LENGTH));
	}
	if (notification.failures.size() > MAX_FAILURE_LINES) {
		lines.push_back("… and " + std::to_string(notification.failures.size() - MAX_FAILURE_LINES) + " more (see ingest_failures / logs/ingest.jsonl)");
	}
	return truncate_to(join(lines, "\n"), maximum);
}

}
