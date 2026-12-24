// Domain: judgment-outcome
#include "outcome/create_outcome_followup_relay.hpp"

#include <utility>

#include "questions/concordia_question_channel.hpp"

namespace gn::outcome {

std::unique_ptr<OutcomeFollowupRelay> create_outcome_followup_relay(const config::GeniusConfig& config, OutcomeFollowupRelayWiring wiring) {
	const log::WarningSink warn = wiring.warning_sink ? std::move(wiring.warning_sink) : log::stderr_warning_sink();
	if (!config.outcome.followup_enabled) {
		warn("[outcome] outcome follow-ups are disabled (outcome.followupEnabled is false)");
		return nullptr;
	}
	if (!config.questions.discord_enabled) {
		warn("[outcome] outcome follow-ups are disabled (questions.discordEnabled is false)");
		return nullptr;
	}
	if (!config.notify.concordia_base_url.has_value()) {
		warn("[outcome] outcome follow-ups are disabled (notify.concordiaBaseUrl is null)");
		return nullptr;
	}
	auto channel = std::make_shared<questions::ConcordiaQuestionChannel>(questions::ConcordiaQuestionChannelOptions{
		.base_url = *config.notify.concordia_base_url,
		.fetch = std::move(wiring.fetch),
		.warning_sink = warn,
	});
	return std::make_unique<OutcomeFollowupRelay>(OutcomeFollowupRelayOptions{
		.channel = std::move(channel),
		.followups = std::move(wiring.followups),
		.card_by_id = std::move(wiring.card_by_id),
		.record_outcome = std::move(wiring.record_outcome),
		.delay_days = config.outcome.followup_delay_days,
		.window_days = config.outcome.followup_window_days,
		.max_per_run = config.outcome.max_per_run,
		.decider_discord_user_id = config.questions.decider_discord_user_id,
		.clock = std::move(wiring.clock),
		.warning_sink = warn,
		.proposals = std::move(wiring.proposals),
	});
}

}
