// Domain: active-questioning
#include "questions/discord_question_relay.hpp"

#include <stdexcept>
#include <utility>

namespace gn::questions {
namespace {

std::string describe(const std::exception& error) { return error.what(); }

}

DiscordQuestionRelay::DiscordQuestionRelay(DiscordQuestionRelayOptions options) : options_(std::move(options)) {
	const DiscordQuestionQueuePorts& queue = options_.queue;
	if (!options_.answer || !options_.channel || !queue.list_unasked || !queue.mark_asked || !queue.earliest_outstanding_asked_at || !queue.find_by_discord_message_id) {
		throw std::invalid_argument("DiscordQuestionRelay needs a channel, every queue port and answer");
	}
	if (!options_.warning_sink) options_.warning_sink = log::stderr_warning_sink();
}

DiscordQuestionRelayResult DiscordQuestionRelay::run() {
	const std::int64_t asked = publish();
	return { .asked = asked, .answered = collect() };
}

std::int64_t DiscordQuestionRelay::publish() {
	std::int64_t asked = 0;
	for (const QuestionQueueEntry& question : options_.queue.list_unasked(options_.max_per_run)) {
		try {
			const std::string message_id = options_.channel->ask(question);
			options_.queue.mark_asked(question.id, message_id);
			asked += 1;
		} catch (const std::exception& error) {
			options_.warning_sink("[questions] failed to post question " + question.id + " to Discord: " + describe(error));
		}
	}
	return asked;
}

std::int64_t DiscordQuestionRelay::collect() {
	//判断者が決まっていないまま取り込むと、誰の判断か分からないカードがクローンへ混ざる。何も取り込まずに 1 行出して戻る
	//(黙って片方だけを動かさない)
	if (!options_.decider_discord_user_id.has_value()) {
		options_.warning_sink("[questions] questions.deciderDiscordUserId is unset; Discord answers are not ingested");
		return 0;
	}
	const std::optional<std::int64_t> earliest_asked_at = options_.queue.earliest_outstanding_asked_at();
	if (!earliest_asked_at.has_value()) return 0;
	std::vector<ConcordiaChatMessage> replies;
	try {
		//Genius の時刻は Unix ミリ秒、Concordia の chat は ts を Unix 秒で持って絞る。この境目で直さないと、ずっと大きい
		//ミリ秒の値のせいで毎回「未来から」の問い合わせになる (Math.floor(ms / 1000)。時刻は負にならない)
		replies = options_.channel->replies(*earliest_asked_at / 1'000);
	} catch (const std::exception& error) {
		options_.warning_sink("[questions] failed to read Discord replies: " + describe(error));
		return 0;
	}

	std::int64_t answered = 0;
	for (const ConcordiaChatMessage& reply : replies) {
		//ChatReplySource は in_reply_to の無い返信を落として返す
		const std::optional<QuestionQueueEntry> question = options_.queue.find_by_discord_message_id(std::to_string(reply.in_reply_to.value_or(0)));
		//こちらの質問ではないか、ほかで答え済み・取り下げ済み
		if (!question.has_value()) continue;
		if (question->status == "discarded") {
			//終わったセッション由来として捨てた質問への後からの返信は取り込まない (spec/feature/operations.md §14)。捨てたことは警告で見せる
			options_.warning_sink("[questions] ignored a late Discord answer to " + question->id + ": question was discarded (" +
				question->discard_reason.value_or("unknown reason") + ")");
			continue;
		}
		if (question->status != "open") continue;
		//Genius は特定の 1 人の判断のクローンなので、別の人の回答は取り込まない (2026-09-03 の指示)。捨てたことは警告で見せる:
		//答えたのに黙って消えると、答えた人は「反映された」と思い込む。相手の id は載せない
		const std::optional<std::string> author_id = reply_author_discord_user_id(reply);
		if (author_id != options_.decider_discord_user_id) {
			options_.warning_sink(!author_id.has_value() ? "[questions] ignored an answer to " + question->id + " from an unidentified author"
														 : "[questions] ignored an answer to " + question->id + " from a non-decider");
			continue;
		}
		try {
			options_.answer({ .question_id = question->id, .text = reply.text, .answered_via = "discord", .answered_by = author_id, .winner_card_id = std::nullopt });
			answered += 1;
		} catch (const std::exception& error) {
			options_.warning_sink("[questions] failed to apply the Discord answer to " + question->id + ": " + describe(error));
		}
	}
	return answered;
}

}
