// Domain: active-questioning
//test/questions/discord-relay.test.ts の移植 (Concordia の質問の口と Discord の中継。ingest の後の処理の 3 件は ingest_question_hook_test.cpp)
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "check.hpp"
#include "config/errors.hpp"
#include "json/parse.hpp"
#include "questions/concordia_question_channel.hpp"
#include "questions/discord_question_relay.hpp"
#include "text/js_string.hpp"

using namespace gn::questions;

namespace {

const std::string BASE_URL = "http://127.0.0.1:11111";

QuestionRecord question() {
	QuestionRecord record;
	record.id = "Q1";
	record.question = "この場面ではどう判断しますか?";
	record.context = "検索の top1 類似度が閾値未満だった";
	record.category = "review";
	record.domain = "work";
	record.visibility = "public";
	record.gap_kind = "retrieval-miss";
	record.status = "open";
	record.created_at = 1;
	record.targets = { { .kind = "query_log", .id = "LOG1" } };
	return record;
}

QuestionQueueEntry entry(const QuestionRecord& record = question()) {
	QuestionQueueEntry queued;
	static_cast<QuestionRecord&>(queued) = record;
	return queued;
}

struct Call {
	std::string url;
	portus::FetchRequest request;
};

gn::net::Fetch respond(std::vector<Call>& calls, std::string body, int status = 200) {
	return [&calls, body = std::move(body), status](const std::string& url, const portus::FetchRequest& request) {
		calls.push_back({ url, request });
		portus::FetchResponse response;
		response.status = status;
		response.body = body;
		return response;
	};
}

ConcordiaQuestionChannel channel_with(gn::net::Fetch fetch, gn::log::WarningSink warnings = [](const std::string&) {}) {
	return ConcordiaQuestionChannel({ .base_url = BASE_URL, .fetch = std::move(fetch), .warning_sink = std::move(warnings) });
}

const std::string POSTED = R"({"message":{"id":4321,"channel":"genius","author_label":"Genius","ts":1,"text":"x","in_reply_to":null}})";

}

GN_TEST("posts a public question and returns the message id as text") {
	std::vector<Call> calls;
	auto channel = channel_with(respond(calls, POSTED));

	GN_CHECK_EQ(channel.ask(question()), std::string("4321"));

	GN_CHECK_EQ(calls.size(), std::size_t{ 1 });
	GN_CHECK_EQ(calls[0].url, BASE_URL + "/v1/chat");
	GN_CHECK_EQ(calls[0].request.method, std::string("POST"));
	const gn::json::Value body = gn::json::parse(calls[0].request.body);
	GN_CHECK_EQ(body.find("channel")->as_string(), std::string("genius"));
	GN_CHECK_EQ(body.find("author_label")->as_string(), std::string("Genius"));
	GN_CHECK(body.find("session_id")->is_null());
	GN_CHECK(body.find("text")->as_string().find("この場面ではどう判断しますか?") != std::string::npos);
}

GN_TEST("sends a sensitive question to the dedicated genius channel") {
	//genius は meta カテゴリの下で channel-archives の対象外 = Tier 1 の取り込みへ戻らない。それが sensitive を許せる根拠 (spec §3.2)
	std::vector<Call> calls;
	auto channel = channel_with(respond(calls, R"({"message":{"id":99,"channel":"genius","author_label":"Genius","ts":1,"text":"x","in_reply_to":null}})"));
	auto sensitive = question();
	sensitive.visibility = "sensitive";

	GN_CHECK_EQ(channel.ask(sensitive), std::string("99"));
	GN_CHECK_EQ(gn::json::parse(calls[0].request.body).find("channel")->as_string(), std::string("genius"));
}

GN_TEST("still refuses contradiction questions regardless of visibility") {
	std::vector<Call> calls;
	auto channel = channel_with(respond(calls, POSTED));
	auto contradiction = question();
	contradiction.visibility = "sensitive";
	contradiction.gap_kind = "contradiction";

	GN_CHECK_THROWS_WITH(channel.ask(contradiction), UnsupportedQuestionEgressError, "must be answered in the WebUI");
	GN_CHECK(calls.empty());
}

GN_TEST("refuses to send contradiction questions that require a WebUI winner") {
	std::vector<Call> calls;
	auto channel = channel_with(respond(calls, POSTED));
	auto contradiction = question();
	contradiction.gap_kind = "contradiction";

	GN_CHECK_THROWS_WITH(channel.ask(contradiction), UnsupportedQuestionEgressError, "Q1");
	GN_CHECK(calls.empty());
}

GN_TEST("keeps evidence out of the posted text") {
	const std::string text = format_question_text(question());
	GN_CHECK(text.find("LOG1") == std::string::npos);
	GN_CHECK(text.find("E:\\") == std::string::npos);
	GN_CHECK(text.find("retrieval-miss") == std::string::npos);
	GN_CHECK(text.find("review") == std::string::npos);
	GN_CHECK_EQ(text, std::string("[genius] この場面ではどう判断しますか?\n検索の top1 類似度が閾値未満だった\nこの投稿へ返信すると回答として取り込みます。"));
}

GN_TEST("drops replies without in_reply_to and Genius' own messages") {
	std::vector<Call> calls;
	auto channel = channel_with(respond(calls, R"({"messages":[
		{"id":1,"channel":"genius","author_label":"neco","ts":5,"text":"answer","in_reply_to":4321,"metadata":{"discord_user_id":"U-neco"}},
		{"id":2,"channel":"genius","author_label":"neco","ts":6,"text":"unrelated","in_reply_to":null},
		{"id":3,"channel":"genius","author_label":"Genius","ts":7,"text":"own","in_reply_to":4321}
	]})"));

	const auto replies = channel.replies(4);

	GN_CHECK_EQ(replies.size(), std::size_t{ 1 });
	GN_CHECK_EQ(replies[0].id, std::int64_t{ 1 });
	GN_CHECK(reply_author_discord_user_id(replies[0]) == std::optional<std::string>("U-neco"));
	GN_CHECK_EQ(calls[0].url, BASE_URL + "/v1/chat?channel=genius&since=4&limit=200");
	GN_CHECK_EQ(calls[0].request.method, std::string("GET"));
}

GN_TEST("warns when Concordia saturates its bounded newest-first reply window") {
	std::vector<std::string> warnings;
	std::string messages = R"({"messages":[)";
	for (int index = 0; index < 200; ++index) {
		if (index > 0) messages += ",";
		messages += R"({"id":)" + std::to_string(index + 1) + R"(,"channel":"genius","author_label":"neco","ts":)" + std::to_string(index + 1) +
			R"(,"text":"answer","in_reply_to":4321})";
	}
	messages += "]}";
	std::vector<Call> calls;
	auto channel = channel_with(respond(calls, messages), [&warnings](const std::string& message) { warnings.push_back(message); });

	GN_CHECK_EQ(channel.replies(0).size(), std::size_t{ 200 });
	GN_CHECK_EQ(warnings.size(), std::size_t{ 1 });
	GN_CHECK(warnings[0].find("older replies may be omitted") != std::string::npos);
}

//以下は Concordia の口について C++ 版で足したケース

GN_TEST("refuses replies and posts whose shape differs from Concordia's serialize()") {
	std::vector<Call> calls;
	const auto bad = [&calls](std::string body) { return channel_with(respond(calls, std::move(body))); };
	GN_CHECK_THROWS_WITH(bad(R"({"message":{"id":0,"channel":"genius","author_label":"Genius","ts":1,"text":"x","in_reply_to":null}})").post("x"),
		ConcordiaChatShapeError, "id");
	GN_CHECK_THROWS_WITH(bad(R"({"message":{"id":1.5,"channel":"genius","author_label":"Genius","ts":1,"text":"x","in_reply_to":null}})").post("x"),
		ConcordiaChatShapeError, "id");
	GN_CHECK_THROWS_WITH(bad(R"({"message":{"id":1,"channel":"consultation","author_label":"Genius","ts":1,"text":"x","in_reply_to":null}})").post("x"),
		ConcordiaChatShapeError, "channel");
	GN_CHECK_THROWS_WITH(bad(R"({"message":{"id":1,"channel":"genius","author_label":"Genius","ts":1,"text":"x"}})").post("x"), ConcordiaChatShapeError,
		"in_reply_to");
	GN_CHECK_THROWS_WITH(bad(R"({"messages":[{"id":1,"channel":"genius","author_label":"n","ts":1,"text":"x","in_reply_to":2,"metadata":{"discord_user_id":""}}]})")
							 .replies(0),
		ConcordiaChatShapeError, "discord_user_id");
	GN_CHECK_THROWS_WITH(bad(R"({"messages":[{"id":1,"channel":"genius","author_label":"n","ts":1,"text":"x","in_reply_to":2,"metadata":"U"}]})").replies(0),
		ConcordiaChatShapeError, "metadata");
	GN_CHECK_THROWS_WITH(bad(R"({"items":[]})").replies(0), ConcordiaChatShapeError, "messages");
	//metadata は null でも、余分な key があってもよい (zod の .nullable().optional() と .loose())
	const auto loose = bad(R"({"messages":[{"id":1,"channel":"genius","author_label":"n","ts":1.5,"text":"x","in_reply_to":2,"metadata":null,"extra":true}]})")
						   .replies(0);
	GN_CHECK_EQ(loose.size(), std::size_t{ 1 });
	GN_CHECK(!reply_author_discord_user_id(loose[0]).has_value());
}

GN_TEST("reports unreachable, rejected and non-JSON chat requests without the body") {
	auto unreachable = channel_with([](const std::string&, const portus::FetchRequest&) -> portus::FetchResponse { throw portus::FetchError("ECONNREFUSED"); });
	GN_CHECK_THROWS_WITH(unreachable.replies(0), ConcordiaQuestionChannelError, "Concordia chat request to /v1/chat failed");
	std::vector<Call> calls;
	GN_CHECK_THROWS_WITH(channel_with(respond(calls, "secret", 503)).post("x"), ConcordiaQuestionChannelError, "HTTP 503");
	GN_CHECK_THROWS_WITH(channel_with(respond(calls, "secret")).post("x"), ConcordiaQuestionChannelError, "non-JSON");
	GN_CHECK_THROWS_WITH(ConcordiaQuestionChannel({ .base_url = "http://example.com", .fetch = {}, .warning_sink = {} }), gn::config::ConfigError, "loopback");
}

GN_TEST("cuts posted text to 2000 UTF-16 units with an ellipsis") {
	std::vector<Call> calls;
	auto channel = channel_with(respond(calls, POSTED));
	std::string long_text;
	for (int i = 0; i < 1500; ++i) long_text += "判断";
	(void)channel.post(long_text);
	const std::string sent = gn::json::parse(calls[0].request.body).find("text")->as_string();
	GN_CHECK_EQ(gn::text::utf16_length(sent), std::size_t{ 2000 });
	GN_CHECK(sent.ends_with("…"));
}

//Discord の中継

namespace {

struct FakeChannel final : QuestionChannel {
	std::function<std::string(const QuestionRecord&)> on_ask;
	std::function<std::vector<ConcordiaChatMessage>(std::int64_t)> on_replies;

	std::string ask(const QuestionRecord& record) override { return on_ask(record); }
	std::vector<ConcordiaChatMessage> replies(std::int64_t since) override { return on_replies(since); }
};

ConcordiaChatMessage reply(std::int64_t id, std::string text, std::optional<std::int64_t> in_reply_to, std::optional<std::string> author) {
	return { .id = id, .channel = "genius", .author_label = "neco", .ts = 11, .text = std::move(text), .in_reply_to = in_reply_to, .discord_user_id = std::move(author) };
}

struct Recorder {
	std::vector<std::pair<std::string, std::string>> asked;
	std::vector<AnswerQuestionInput> answered;
	std::vector<std::int64_t> reply_since;
	std::vector<std::string> warnings;
};

DiscordQuestionQueuePorts queue_ports(Recorder& recorder, std::vector<QuestionQueueEntry> unasked, std::optional<std::int64_t> earliest,
	std::function<std::optional<QuestionQueueEntry>(const std::string&)> find) {
	return {
		.list_unasked = [unasked](std::int64_t) { return unasked; },
		.mark_asked = [&recorder](const std::string& id, const std::string& message_id) { recorder.asked.emplace_back(id, message_id); },
		.earliest_outstanding_asked_at = [earliest] { return earliest; },
		.find_by_discord_message_id = std::move(find),
	};
}

//GCC 15 の TSan ビルドが呼び出しの中の一時的な vector に free-nonheap-object の誤検知を出すので、名前の付いた値を渡す
const std::vector<QuestionQueueEntry> NO_UNASKED;

std::optional<QuestionQueueEntry> ours(const std::string& id) {
	if (id != "4321") return std::nullopt;
	auto record = question();
	record.discord_message_id = "4321";
	return entry(record);
}

//回答の取り込みだけを見るための最小の構成。返信の投稿者だけを差し替える
DiscordQuestionRelay collect_only_relay(Recorder& recorder, std::optional<std::string> decider, std::optional<std::string> reply_author) {
	auto channel = std::make_shared<FakeChannel>();
	channel->on_ask = [](const QuestionRecord&) { return std::string("4321"); };
	channel->on_replies = [reply_author](std::int64_t) { return std::vector<ConcordiaChatMessage>{ reply(1, "こう判断する", 4321, reply_author) }; };
	return DiscordQuestionRelay({
		.answer = [&recorder](const AnswerQuestionInput& input) { recorder.answered.push_back(input); },
		.channel = channel,
		.queue = queue_ports(recorder, NO_UNASKED, 10'500, ours),
		.max_per_run = 5,
		.decider_discord_user_id = std::move(decider),
		.warning_sink = [&recorder](const std::string& message) { recorder.warnings.push_back(message); },
	});
}

std::string joined(const std::vector<std::string>& lines) {
	std::string text;
	for (const auto& line : lines) text += line + " ";
	return text;
}

}

GN_TEST("posts unasked questions and applies replies to the matching question") {
	Recorder recorder;
	auto channel = std::make_shared<FakeChannel>();
	channel->on_ask = [](const QuestionRecord&) { return std::string("4321"); };
	channel->on_replies = [&recorder](std::int64_t since) {
		recorder.reply_since.push_back(since);
		return std::vector<ConcordiaChatMessage>{ reply(1, "こう判断する", 4321, "U-neco"), reply(2, "別スレッド", 9999, "U-neco") };
	};
	const std::vector<QuestionQueueEntry> unasked{ entry() };
	DiscordQuestionRelay relay({
		.answer = [&recorder](const AnswerQuestionInput& input) { recorder.answered.push_back(input); },
		.channel = channel,
		.queue = queue_ports(recorder, unasked, 10'500, ours),
		.max_per_run = 5,
		.decider_discord_user_id = "U-neco",
		.warning_sink = [](const std::string&) {},
	});

	GN_CHECK(relay.run() == (DiscordQuestionRelayResult{ .asked = 1, .answered = 1 }));
	const std::vector<std::pair<std::string, std::string>> expected_asked{ { "Q1", "4321" } };
	const std::vector<std::int64_t> expected_since{ 10 };
	GN_CHECK(recorder.asked == expected_asked);
	GN_CHECK(recorder.reply_since == expected_since);
	//知らないメッセージ id への返信は触らない
	GN_CHECK_EQ(recorder.answered.size(), std::size_t{ 1 });
	GN_CHECK_EQ(recorder.answered[0].question_id, std::string("Q1"));
	GN_CHECK_EQ(recorder.answered[0].answered_via, std::string("discord"));
	GN_CHECK_EQ(recorder.answered[0].text, std::string("こう判断する"));
	GN_CHECK(recorder.answered[0].answered_by == std::optional<std::string>("U-neco"));
	GN_CHECK(!recorder.answered[0].winner_card_id.has_value());
}

GN_TEST("records who decided, so the card carries its author") {
	Recorder recorder;
	GN_CHECK(collect_only_relay(recorder, "U-neco", "U-neco").run() == (DiscordQuestionRelayResult{ .asked = 0, .answered = 1 }));
	GN_CHECK(recorder.answered[0].answered_by == std::optional<std::string>("U-neco"));
}

GN_TEST("ignores an answer from someone other than the decider") {
	//Genius は特定の 1 人の判断のクローンなので、別の人の判断を取り込むと汚れる
	Recorder recorder;
	GN_CHECK(collect_only_relay(recorder, "U-neco", "U-someone-else").run() == (DiscordQuestionRelayResult{ .asked = 0, .answered = 0 }));
	GN_CHECK(recorder.answered.empty());
	//黙って捨てない (答えた側が「反映された」と思い込まないように残す)
	GN_CHECK(joined(recorder.warnings).find("non-decider") != std::string::npos);
	GN_CHECK(joined(recorder.warnings).find("U-someone-else") == std::string::npos);
}

GN_TEST("ignores a reply whose author cannot be identified") {
	Recorder recorder;
	GN_CHECK(collect_only_relay(recorder, "U-neco", std::nullopt).run() == (DiscordQuestionRelayResult{ .asked = 0, .answered = 0 }));
	GN_CHECK(recorder.answered.empty());
	GN_CHECK(joined(recorder.warnings).find("unidentified author") != std::string::npos);
}

GN_TEST("ingests nothing while the decider is unconfigured") {
	Recorder recorder;
	GN_CHECK(collect_only_relay(recorder, std::nullopt, "U-neco").run() == (DiscordQuestionRelayResult{ .asked = 0, .answered = 0 }));
	GN_CHECK(recorder.answered.empty());
	GN_CHECK(joined(recorder.warnings).find("deciderDiscordUserId is unset") != std::string::npos);
}

GN_TEST("keeps going when one question fails to post") {
	Recorder recorder;
	auto bad = question();
	bad.id = "QBAD";
	auto ok = question();
	ok.id = "QOK";
	const std::vector<QuestionQueueEntry> two_unasked{ entry(bad), entry(ok) };
	auto channel = std::make_shared<FakeChannel>();
	channel->on_ask = [](const QuestionRecord& record) -> std::string {
		if (record.id == "QBAD") throw std::runtime_error("Concordia rejected it");
		return "1";
	};
	channel->on_replies = [](std::int64_t) -> std::vector<ConcordiaChatMessage> { throw std::logic_error("unused"); };
	DiscordQuestionRelay relay({
		.answer = [](const AnswerQuestionInput&) { throw std::logic_error("unused"); },
		.channel = channel,
		.queue = queue_ports(recorder, two_unasked, std::nullopt, [](const std::string&) { return std::optional<QuestionQueueEntry>{}; }),
		.max_per_run = 5,
		.decider_discord_user_id = "U-neco",
		.warning_sink = [&recorder](const std::string& message) { recorder.warnings.push_back(message); },
	});

	GN_CHECK_EQ(relay.run().asked, std::int64_t{ 1 });
	GN_CHECK(joined(recorder.warnings).find("QBAD") != std::string::npos);
}

//以下は中継について C++ 版で足したケース (TS 版の分岐で、TS のテストが触れていないもの)

GN_TEST("ignores late answers to discarded or already answered questions") {
	Recorder recorder;
	auto channel = std::make_shared<FakeChannel>();
	channel->on_ask = [](const QuestionRecord&) { return std::string("1"); };
	channel->on_replies = [](std::int64_t) {
		return std::vector<ConcordiaChatMessage>{ reply(1, "late", 100, "U-neco"), reply(2, "again", 200, "U-neco") };
	};
	DiscordQuestionRelay relay({
		.answer = [&recorder](const AnswerQuestionInput& input) { recorder.answered.push_back(input); },
		.channel = channel,
		.queue = queue_ports(recorder, NO_UNASKED, 1'000,
			[](const std::string& id) -> std::optional<QuestionQueueEntry> {
				auto record = question();
				if (id == "100") {
					record.id = "QD";
					record.status = "discarded";
					record.discard_reason = "ended-session";
				} else {
					record.id = "QA";
					record.status = "answered";
				}
				return entry(record);
			}),
		.max_per_run = 5,
		.decider_discord_user_id = "U-neco",
		.warning_sink = [&recorder](const std::string& message) { recorder.warnings.push_back(message); },
	});

	GN_CHECK(relay.run() == (DiscordQuestionRelayResult{ .asked = 0, .answered = 0 }));
	GN_CHECK(recorder.answered.empty());
	const std::vector<std::string> expected_warnings{ "[questions] ignored a late Discord answer to QD: question was discarded (ended-session)" };
	GN_CHECK(recorder.warnings == expected_warnings);
}

GN_TEST("warns and counts nothing when replies cannot be read or an answer fails") {
	Recorder unreadable;
	auto down = std::make_shared<FakeChannel>();
	down->on_ask = [](const QuestionRecord&) { return std::string("1"); };
	down->on_replies = [](std::int64_t) -> std::vector<ConcordiaChatMessage> { throw ConcordiaQuestionChannelError("Concordia chat request to /v1/chat failed"); };
	DiscordQuestionRelay relay({
		.answer = [](const AnswerQuestionInput&) {},
		.channel = down,
		.queue = queue_ports(unreadable, NO_UNASKED, 1'000, ours),
		.max_per_run = 5,
		.decider_discord_user_id = "U-neco",
		.warning_sink = [&unreadable](const std::string& message) { unreadable.warnings.push_back(message); },
	});
	GN_CHECK(relay.run() == (DiscordQuestionRelayResult{ .asked = 0, .answered = 0 }));
	const std::vector<std::string> unreadable_expected{ "[questions] failed to read Discord replies: Concordia chat request to /v1/chat failed" };
	GN_CHECK(unreadable.warnings == unreadable_expected);

	Recorder failing;
	auto channel = std::make_shared<FakeChannel>();
	channel->on_ask = [](const QuestionRecord&) { return std::string("1"); };
	channel->on_replies = [](std::int64_t) { return std::vector<ConcordiaChatMessage>{ reply(1, "こう判断する", 4321, "U-neco") }; };
	DiscordQuestionRelay failing_relay({
		.answer = [](const AnswerQuestionInput&) { throw std::runtime_error("LLM down"); },
		.channel = channel,
		.queue = queue_ports(failing, NO_UNASKED, 1'000, ours),
		.max_per_run = 5,
		.decider_discord_user_id = "U-neco",
		.warning_sink = [&failing](const std::string& message) { failing.warnings.push_back(message); },
	});
	GN_CHECK(failing_relay.run() == (DiscordQuestionRelayResult{ .asked = 0, .answered = 0 }));
	const std::vector<std::string> failing_expected{ "[questions] failed to apply the Discord answer to Q1: LLM down" };
	GN_CHECK(failing.warnings == failing_expected);
}

GN_TEST("requires a channel, every queue port and answer") {
	Recorder recorder;
	GN_CHECK_THROWS_WITH(DiscordQuestionRelay({ .answer = {}, .channel = std::make_shared<FakeChannel>(), .queue = queue_ports(recorder, NO_UNASKED, std::nullopt, ours),
							 .max_per_run = 1, .decider_discord_user_id = std::nullopt, .warning_sink = {} }),
		std::invalid_argument, "answer");
	GN_CHECK_THROWS_WITH(DiscordQuestionRelay({ .answer = [](const AnswerQuestionInput&) {}, .channel = nullptr, .queue = queue_ports(recorder, NO_UNASKED, std::nullopt, ours),
							 .max_per_run = 1, .decider_discord_user_id = std::nullopt, .warning_sink = {} }),
		std::invalid_argument, "channel");
}

GN_TEST_MAIN()
