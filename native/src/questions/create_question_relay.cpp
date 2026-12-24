// Domain: active-questioning
//@implements SPEC-GENIUS-ACTIVE-QUESTION-DISCORD
#include "questions/create_question_relay.hpp"

#include <utility>

#include "questions/concordia_question_channel.hpp"

namespace gn::questions {

std::unique_ptr<DiscordQuestionRelay> create_question_relay(const config::GeniusConfig& config, QuestionRelayWiring wiring) {
	const log::WarningSink warn = wiring.warning_sink ? std::move(wiring.warning_sink) : log::stderr_warning_sink();
	if (!config.questions.discord_enabled) {
		warn("[questions] Discord questions are disabled (questions.discordEnabled is false)");
		return nullptr;
	}
	if (!config.notify.concordia_base_url.has_value()) {
		warn("[questions] Discord questions are disabled (notify.concordiaBaseUrl is null)");
		return nullptr;
	}
	if (!config.questions.decider_discord_user_id.has_value()) {
		warn("[questions] questions.deciderDiscordUserId is unset; questions are posted but Discord answers are not ingested");
	}
	auto channel = std::make_shared<ConcordiaQuestionChannel>(ConcordiaQuestionChannelOptions{
		.base_url = *config.notify.concordia_base_url,
		.fetch = std::move(wiring.fetch),
		.warning_sink = warn,
	});
	return std::make_unique<DiscordQuestionRelay>(DiscordQuestionRelayOptions{
		.answer = std::move(wiring.answer),
		.channel = std::move(channel),
		.queue = std::move(wiring.queue),
		.max_per_run = config.questions.max_per_run,
		.decider_discord_user_id = config.questions.decider_discord_user_id,
		.warning_sink = warn,
	});
}

}
