// Domain: notification
//外への口の組み立て (src/runtime/create-runtime.ts の createQuestionRelay・createElegantiaRoute・createRunNotifier と
//src/outcome/create-outcome-followup-relay.ts)。無効は許すが、理由を 1 行出して黙らない
#include <string>
#include <vector>

#include "check.hpp"
#include "config/errors.hpp"
#include "elegantia/create_elegantia_route.hpp"
#include "ingest/create_run_notifier.hpp"
#include "outcome/create_outcome_followup_relay.hpp"
#include "questions/create_question_relay.hpp"

namespace {

gn::config::GeniusConfig enabled_config() {
	gn::config::GeniusConfig config;
	config.notify.concordia_base_url = "http://127.0.0.1:14500";
	config.questions.discord_enabled = true;
	config.questions.max_per_run = 3;
	config.questions.decider_discord_user_id = "U-neco";
	config.outcome.followup_enabled = true;
	config.outcome.followup_delay_days = 14;
	config.outcome.followup_window_days = 7;
	config.outcome.max_per_run = 5;
	config.elegantia.base_url = "http://127.0.0.1:17999";
	config.elegantia.threshold = 0.7;
	config.elegantia.timeout_ms = 1'000;
	config.elegantia.max_per_run = 50;
	return config;
}

struct Sink {
	std::vector<std::string> lines;
	gn::log::WarningSink sink() {
		return [this](const std::string& line) { lines.push_back(line); };
	}
};

gn::questions::QuestionRelayWiring question_wiring(Sink& warnings) {
	return {
		.answer = [](const gn::questions::AnswerQuestionInput&) {},
		.queue = {
			.list_unasked = [](std::int64_t) { return std::vector<gn::questions::QuestionQueueEntry>{}; },
			.mark_asked = [](const std::string&, const std::string&) {},
			.earliest_outstanding_asked_at = [] { return std::optional<std::int64_t>{}; },
			.find_by_discord_message_id = [](const std::string&) { return std::optional<gn::questions::QuestionQueueEntry>{}; },
		},
		.fetch = {},
		.warning_sink = warnings.sink(),
	};
}

gn::outcome::OutcomeFollowupRelayWiring outcome_wiring(Sink& warnings) {
	return {
		.followups = {
			.list_due = [](const gn::outcome::FollowupWindow&, std::int64_t) { return std::vector<gn::domain::CloneCard>{}; },
			.mark_asked = [](const std::string&, const std::string&) {},
			.find_by_discord_message_id = [](const std::string&) { return std::optional<gn::outcome::OutcomeFollowup>{}; },
			.mark_answered = [](const std::string&) {},
			.earliest_outstanding_asked_at = [] { return std::optional<std::int64_t>{}; },
		},
		.card_by_id = [](const std::string&) { return std::optional<gn::domain::CloneCard>{}; },
		.record_outcome = [](const std::string&, const gn::domain::RecordOutcomeInput&, const std::string&) {},
		.fetch = {},
		.clock = {},
		.warning_sink = warnings.sink(),
	};
}

struct NoOutbox final : gn::elegantia::ElegantiaOutbox {
	void enqueue(const std::string&) override {}
	std::vector<gn::elegantia::ElegantiaOutboxRow> list_pending(std::int64_t) override { return {}; }
	void mark_classified(const std::string&, bool, double) override {}
	void mark_sent(const std::string&, const std::string&) override {}
	void mark_skipped(const std::string&) override {}
	void record_failure(const std::string&, gn::elegantia::ElegantiaOutboxStage, const std::string&) override {}
};

struct NoClassifier final : gn::classify::Classifier {
	gn::classify::NoulJudgment noul(const gn::classify::NoulRequest&) override { throw std::logic_error("unused"); }
	gn::classify::ChoiceJudgment choice(const gn::classify::ChoiceRequest&) override { throw std::logic_error("unused"); }
};

}

GN_TEST("builds the question relay and says when answers are not ingested") {
	Sink warnings;
	GN_CHECK(gn::questions::create_question_relay(enabled_config(), question_wiring(warnings)) != nullptr);
	GN_CHECK(warnings.lines.empty());

	auto no_decider = enabled_config();
	no_decider.questions.decider_discord_user_id = std::nullopt;
	GN_CHECK(gn::questions::create_question_relay(no_decider, question_wiring(warnings)) != nullptr);
	GN_CHECK(warnings.lines == std::vector<std::string>{
		"[questions] questions.deciderDiscordUserId is unset; questions are posted but Discord answers are not ingested" });

	Sink disabled;
	auto off = enabled_config();
	off.questions.discord_enabled = false;
	GN_CHECK(gn::questions::create_question_relay(off, question_wiring(disabled)) == nullptr);
	auto no_concordia = enabled_config();
	no_concordia.notify.concordia_base_url = std::nullopt;
	GN_CHECK(gn::questions::create_question_relay(no_concordia, question_wiring(disabled)) == nullptr);
	GN_CHECK(disabled.lines == (std::vector<std::string>{
		"[questions] Discord questions are disabled (questions.discordEnabled is false)",
		"[questions] Discord questions are disabled (notify.concordiaBaseUrl is null)",
	}));
}

GN_TEST("builds the outcome follow-up relay only when every switch is on") {
	Sink warnings;
	GN_CHECK(gn::outcome::create_outcome_followup_relay(enabled_config(), outcome_wiring(warnings)) != nullptr);
	GN_CHECK(warnings.lines.empty());

	auto followups_off = enabled_config();
	followups_off.outcome.followup_enabled = false;
	auto discord_off = enabled_config();
	discord_off.questions.discord_enabled = false;
	auto no_concordia = enabled_config();
	no_concordia.notify.concordia_base_url = std::nullopt;
	for (const auto& config : { followups_off, discord_off, no_concordia }) {
		GN_CHECK(gn::outcome::create_outcome_followup_relay(config, outcome_wiring(warnings)) == nullptr);
	}
	GN_CHECK(warnings.lines == (std::vector<std::string>{
		"[outcome] outcome follow-ups are disabled (outcome.followupEnabled is false)",
		"[outcome] outcome follow-ups are disabled (questions.discordEnabled is false)",
		"[outcome] outcome follow-ups are disabled (notify.concordiaBaseUrl is null)",
	}));
}

GN_TEST("builds the Elegantia route and the run notifier, or says why not") {
	Sink warnings;
	NoOutbox outbox;
	NoClassifier classifier;
	const auto route_wiring = [&] {
		return gn::elegantia::ElegantiaRouteWiring{ .card_by_id = [](const std::string&) { return std::optional<gn::domain::CloneCard>{}; },
			.outbox = outbox, .classifier = classifier, .fetch = {}, .warning_sink = warnings.sink() };
	};
	GN_CHECK(gn::elegantia::create_elegantia_route(enabled_config(), route_wiring()) != nullptr);
	GN_CHECK(gn::ingest::create_run_notifier(enabled_config(), {}, warnings.sink()) != nullptr);
	GN_CHECK(warnings.lines.empty());

	auto off = enabled_config();
	off.elegantia.base_url = std::nullopt;
	off.notify.concordia_base_url = std::nullopt;
	GN_CHECK(gn::elegantia::create_elegantia_route(off, route_wiring()) == nullptr);
	GN_CHECK(gn::ingest::create_run_notifier(off, {}, warnings.sink()) == nullptr);
	GN_CHECK(warnings.lines == (std::vector<std::string>{
		"[elegantia] antipattern registration is disabled (elegantia.enabled is false)",
		"[notify] Concordia run notification is disabled (notify.concordiaBaseUrl is null)",
	}));
}

GN_TEST("refuses a non-loopback Concordia or Elegantia URL instead of disabling quietly") {
	Sink warnings;
	auto remote = enabled_config();
	remote.notify.concordia_base_url = "http://example.com:14500";
	GN_CHECK_THROWS_WITH(gn::questions::create_question_relay(remote, question_wiring(warnings)), gn::config::ConfigError, "loopback");
	GN_CHECK_THROWS_WITH(gn::outcome::create_outcome_followup_relay(remote, outcome_wiring(warnings)), gn::config::ConfigError, "loopback");
	GN_CHECK_THROWS_WITH(gn::ingest::create_run_notifier(remote, {}, warnings.sink()), gn::config::ConfigError, "loopback");
}

GN_TEST("reads the Concordia client token from the environment only, without echoing a bad one") {
	const auto read = [](std::map<std::string, std::string> values) {
		return gn::ingest::read_concordia_client_token(gn::config::fixed_environment(std::move(values)));
	};
	GN_CHECK_EQ(read({}), std::string());
	GN_CHECK_EQ(read({ { "GENIUS_CONCORDIA_CLIENT_TOKEN", " token-1\n" } }), std::string("token-1"));
	for (const char* bad : { "", "  ", "two words", "a\r\nb" }) {
		GN_CHECK_THROWS_WITH(read({ { "GENIUS_CONCORDIA_CLIENT_TOKEN", bad } }), gn::config::ConfigError,
			"GENIUS_CONCORDIA_CLIENT_TOKEN must be printable ASCII without spaces");
	}
}

GN_TEST_MAIN()
