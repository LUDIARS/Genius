// Domain: active-questioning
#pragma once
//Q6 — 出せる質問を Genius の専用チャンネルへ出し、返信を回答として取り込む (src/questions/discord-question-relay.ts の移植、
//spec/feature/active-questioning.md §3.2)
//  返信は、質問を出したメッセージそのものへの返信だけを受ける。チャンネルのほかの投稿は触らない (関係の無い投稿を回答として
//  読むと、誰も同意していない判断のカードができる)。DB の口は関数で受け取る (呼び出しごとに接続を借りるかは配線が決める)
//@implements SPEC-GENIUS-ACTIVE-QUESTION-DISCORD
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "log/warning_sink.hpp"
#include "questions/question_answer_service.hpp"
#include "questions/question_channel_ports.hpp"
#include "questions/question_types.hpp"

namespace gn::questions {

struct DiscordQuestionRelayResult {
	std::int64_t asked = 0;
	std::int64_t answered = 0;

	bool operator==(const DiscordQuestionRelayResult&) const = default;
};

//キューの口 (PgQuestionQueueRepository の同名のメソッド)
struct DiscordQuestionQueuePorts {
	std::function<std::vector<QuestionQueueEntry>(std::int64_t limit)> list_unasked;
	std::function<void(const std::string& id, const std::string& discord_message_id)> mark_asked;
	std::function<std::optional<std::int64_t>()> earliest_outstanding_asked_at;
	std::function<std::optional<QuestionQueueEntry>(const std::string& discord_message_id)> find_by_discord_message_id;
};

struct DiscordQuestionRelayOptions {
	std::function<void(const AnswerQuestionInput& input)> answer;	//QuestionAnswerService::answer
	std::shared_ptr<QuestionChannel> channel;	//空なら std::invalid_argument
	DiscordQuestionQueuePorts queue;
	std::int64_t max_per_run = 0;	//1 回に出す質問の上限 (questions.maxPerRun)
	//判断者の Discord の user id (questions.deciderDiscordUserId)。nullopt (未設定) なら Discord からの回答は 1 件も取り込まない (§4)
	std::optional<std::string> decider_discord_user_id;
	log::WarningSink warning_sink;	//空なら stderr
};

class DiscordQuestionRelay {
public:
	//口のどれかが空なら std::invalid_argument
	explicit DiscordQuestionRelay(DiscordQuestionRelayOptions options);

	//出す 1 回 + 拾う 1 回。1 件の失敗でほかを止めない
	DiscordQuestionRelayResult run();

private:
	std::int64_t publish();
	std::int64_t collect();

	DiscordQuestionRelayOptions options_;
};

}
