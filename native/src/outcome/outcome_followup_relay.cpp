#include "outcome/outcome_followup_relay.hpp"

#include <stdexcept>
#include <utility>

#include "outcome/followup_message.hpp"
#include "outcome/outcome_reply.hpp"

namespace gn::outcome {

OutcomeFollowupRelay::OutcomeFollowupRelay(OutcomeFollowupRelayOptions options) : options_(std::move(options)) {
	const OutcomeFollowupPorts& followups = options_.followups;
	if (!followups.list_due || !followups.mark_asked || !followups.find_by_discord_message_id || !followups.mark_answered ||
		!followups.earliest_outstanding_asked_at || !options_.card_by_id || !options_.record_outcome || !options_.channel) {
		throw std::invalid_argument("OutcomeFollowupRelay needs a channel, every follow-up port, card_by_id and record_outcome");
	}
	if (!options_.clock) options_.clock = clock::now_ms;
	if (!options_.warning_sink) options_.warning_sink = log::stderr_warning_sink();
}

OutcomeFollowupRelayResult OutcomeFollowupRelay::run() {
	const std::int64_t asked = publish();
	return { .asked = asked, .recorded = collect() };
}

std::int64_t OutcomeFollowupRelay::publish() {
	const FollowupWindow window = followup_due_window(options_.clock(), options_.delay_days, options_.window_days);
	std::int64_t asked = 0;
	for (const domain::CloneCard& card : options_.followups.list_due(window, options_.max_per_run)) {
		try {
			const std::string message_id = options_.channel->post(format_outcome_followup_text(card, options_.delay_days));
			options_.followups.mark_asked(card.id, message_id);
			asked += 1;
		} catch (const std::exception& error) {
			options_.warning_sink("[outcome] failed to post the follow-up for card " + card.id + ": " + error.what());
		}
	}
	return asked;
}

std::int64_t OutcomeFollowupRelay::collect() {
	if (!options_.decider_discord_user_id.has_value()) {
		options_.warning_sink("[outcome] questions.deciderDiscordUserId is unset; outcome replies are not ingested");
		return 0;
	}
	const std::optional<std::int64_t> earliest = options_.followups.earliest_outstanding_asked_at();
	if (!earliest.has_value()) return 0;
	std::vector<questions::ConcordiaChatMessage> replies;
	try {
		//Genius は Unix ミリ秒、Concordia の since は Unix 秒 (DiscordQuestionRelay と同じ直し方)
		replies = options_.channel->replies(*earliest / 1'000);
	} catch (const std::exception& error) {
		options_.warning_sink(std::string("[outcome] failed to read follow-up replies: ") + error.what());
		return 0;
	}

	std::int64_t recorded = 0;
	for (const questions::ConcordiaChatMessage& reply : replies) {
		const std::optional<OutcomeFollowup> followup = options_.followups.find_by_discord_message_id(std::to_string(reply.in_reply_to.value_or(0)));
		if (!followup.has_value() || followup->answered_at.has_value()) continue;
		const std::optional<std::string> author_id = questions::reply_author_discord_user_id(reply);
		if (author_id != options_.decider_discord_user_id) {
			options_.warning_sink(!author_id.has_value() ? "[outcome] ignored a reply for card " + followup->card_id + " from an unidentified author"
														 : "[outcome] ignored a reply for card " + followup->card_id + " from a non-decider");
			continue;
		}
		const std::optional<domain::CloneCard> card = options_.card_by_id(followup->card_id);
		if (!card.has_value()) continue;
		const auto parsed = parse_outcome_reply(reply.text, card->judgment);
		if (!parsed.has_value()) {
			//読めない返信は記録しない。配信は開いたままなので、書き直せば次の回に拾う
			options_.warning_sink("[outcome] could not read the reply for card " + card->id + ": " + parsed.error());
			continue;
		}
		try {
			options_.record_outcome(card->id,
				{ .adopted_decision = parsed->adopted_decision, .actual_result = parsed->actual_result, .verdict = parsed->verdict, .recorded_by = *author_id },
				"discord");
			options_.followups.mark_answered(card->id);
			recorded += 1;
		} catch (const std::exception& error) {
			options_.warning_sink("[outcome] failed to record the outcome for card " + card->id + ": " + error.what());
		}
	}
	return recorded;
}

}
