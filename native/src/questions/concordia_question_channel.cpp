// Domain: active-questioning
#include "questions/concordia_question_channel.hpp"

#include <utility>

#include "config/loopback_url.hpp"
#include "json/stringify.hpp"
#include "net/response_json.hpp"
#include "text/js_string.hpp"

namespace gn::questions {
namespace {

//Concordia の /v1/chat の text の上限 (PostSchema.text max 2000、UTF-16 の符号単位)
constexpr std::size_t MAX_TEXT_LENGTH = 2000;
constexpr std::size_t MAX_REPLY_MESSAGES = 200;
//Node 版は待ちの上限を持たない (fetch に signal を渡さない)。Portus は上限が要るので、loopback の Concordia に十分な長さを置く
constexpr int CHAT_TIMEOUT_MS = 10'000;

//補完質問は Genius 専用のチャンネルへ出す (Concordia の channel の enum の値)。作業の相談 (consultation) と同じ面に出すと
//「答えるまで進められない問い」に見えたので、面ごと分けた。
//順序の依存: Concordia が genius を受けるようになる前にこちらを配ると POST /v1/chat が 400 を返し、質問が出せない
//(relay は警告を出して続けるので黙っては消えないが、質問は届かない)。Concordia を先に反映すること
constexpr std::string_view CHANNEL = "genius";
constexpr std::string_view AUTHOR_LABEL = "Genius";

//sensitive な質問を出してよい唯一のチャンネル。genius は Discord の meta カテゴリの下に作られ、Concordia の channel-archives は
//sessions / archive カテゴリの下しか書き出さない (archiveStaleChannels の targetCategories) ので、ここの内容はアーカイブされず
//Genius の Tier 1 の取り込み (channelArchivesDir) へ戻らない。これが sensitive を許せる唯一の根拠なので、送り先のチャンネルを
//変えるときはこの前提を必ず確かめ直すこと (2026-09-03 の指示と実装の確認)
constexpr std::string_view SENSITIVE_ALLOWED_CHANNEL = "genius";

std::string clamp_text(const std::string& text) {
	if (text::utf16_length(text) <= MAX_TEXT_LENGTH) return text;
	return text::js_slice_utf16(text, MAX_TEXT_LENGTH - 1) + "…";
}

std::string path_of(const std::string& url) {
	const std::size_t scheme = url.find("://");
	const std::size_t path = url.find('/', scheme == std::string::npos ? 0 : scheme + 3);
	if (path == std::string::npos) return "/";
	const std::size_t query = url.find('?', path);
	return url.substr(path, query == std::string::npos ? std::string::npos : query - path);
}

}

SensitiveQuestionEgressError::SensitiveQuestionEgressError(const std::string& question_id)
	: std::runtime_error("Question " + question_id + " is sensitive and may only be sent to the " + std::string(SENSITIVE_ALLOWED_CHANNEL) + " channel") {}

UnsupportedQuestionEgressError::UnsupportedQuestionEgressError(const std::string& question_id)
	: std::runtime_error("Contradiction question " + question_id + " must be answered in the WebUI") {}

ConcordiaQuestionChannel::ConcordiaQuestionChannel(ConcordiaQuestionChannelOptions options)
	//new URL("/v1/chat", baseUrl) は baseUrl のパスを捨てて origin に付ける
	: chat_url_(config::assert_loopback_http_url(options.base_url, "notify.concordiaBaseUrl").origin() + "/v1/chat"),
	  fetch_(net::or_default(std::move(options.fetch))),
	  warning_sink_(options.warning_sink ? std::move(options.warning_sink) : log::stderr_warning_sink()) {}

std::string ConcordiaQuestionChannel::ask(const QuestionRecord& question) {
	//sensitive は専用のチャンネルのときだけ許す。CHANNEL を戻すと (= 取り込みへ戻る面へ出すようになると) ここで落ちる。
	//前提が崩れたまま黙って送らないための番人
	if (question.visibility != "public" && CHANNEL != SENSITIVE_ALLOWED_CHANNEL) throw SensitiveQuestionEgressError(question.id);
	if (question.gap_kind == "contradiction") throw UnsupportedQuestionEgressError(question.id);
	return post(format_question_text(question));
}

std::string ConcordiaQuestionChannel::post(const std::string& text) {
	json::Value body = json::Value::object();
	body.set("channel", std::string(CHANNEL));
	body.set("author_label", std::string(AUTHOR_LABEL));
	body.set("session_id", json::Value());
	body.set("text", clamp_text(text));
	portus::FetchRequest http;
	http.method = "POST";
	http.headers.push_back({ "content-type", "application/json" });
	http.body = json::stringify(body);
	const json::Value payload = request(chat_url_, http);
	const json::Value* message = payload.find("message");
	if (message == nullptr) throw ConcordiaChatShapeError("Concordia chat response has no message");
	return std::to_string(parse_concordia_chat_message(*message, CHANNEL).id);
}

std::vector<ConcordiaChatMessage> ConcordiaQuestionChannel::replies(std::int64_t since) {
	const std::string url = chat_url_ + "?channel=" + std::string(CHANNEL) + "&since=" + std::to_string(since) + "&limit=" + std::to_string(MAX_REPLY_MESSAGES);
	portus::FetchRequest http;
	http.method = "GET";
	const json::Value payload = request(url, http);
	const json::Value* list = payload.find("messages");
	if (list == nullptr || !list->is_array()) throw ConcordiaChatShapeError("Concordia chat response has no messages");
	std::vector<ConcordiaChatMessage> messages;
	messages.reserve(list->as_array().size());
	for (const json::Value& item : list->as_array()) messages.push_back(parse_concordia_chat_message(item, CHANNEL));
	if (messages.size() == MAX_REPLY_MESSAGES) {
		warning_sink_("[questions] Concordia reply poll reached its " + std::to_string(MAX_REPLY_MESSAGES) + "-message limit; older replies may be omitted");
	}
	std::vector<ConcordiaChatMessage> replies;
	for (ConcordiaChatMessage& message : messages) {
		if (message.in_reply_to.has_value() && message.author_label != AUTHOR_LABEL) replies.push_back(std::move(message));
	}
	return replies;
}

json::Value ConcordiaQuestionChannel::request(const std::string& url, const portus::FetchRequest& request) {
	portus::FetchRequest timed = request;
	timed.timeout_ms = CHAT_TIMEOUT_MS;
	//return_redirects は既定の false: 3xx は FetchError (Node 版の redirect: "error" と同じく届かない扱い)
	portus::FetchResponse response;
	try {
		response = fetch_(url, timed);
	} catch (const std::exception&) {
		throw ConcordiaQuestionChannelError("Concordia chat request to " + path_of(url) + " failed");
	}
	if (!response.ok()) throw ConcordiaQuestionChannelError("Concordia chat request was rejected with HTTP " + std::to_string(response.status));
	try {
		return net::parse_response_json(response.body);
	} catch (const std::exception&) {
		throw ConcordiaQuestionChannelError("Concordia chat returned a non-JSON body");
	}
}

std::string format_question_text(const QuestionRecord& question) {
	return clamp_text("[genius] " + question.question + "\n" + question.context + "\nこの投稿へ返信すると回答として取り込みます。");
}

}
