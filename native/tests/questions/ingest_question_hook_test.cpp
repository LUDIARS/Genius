// Domain: active-questioning
//Q8 — ingest の後の処理の順と失敗の隔離 (src/questions/ingest-question-hook.ts の振る舞い)
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "ingest/ingest_fakes.hpp"
#include "questions/ingest_question_hook.hpp"

using namespace gn::questions;

namespace {

QuestionGenerationResult two_created() {
	QuestionGenerationResult result;
	result.created.resize(2);
	result.open_count = 4;
	return result;
}

class Steps final : public gn::ingest::IgnoredIngestRun {
public:
	gn::ingest::IngestStop answer = gn::ingest::IngestStop::none;
	std::vector<std::string> lines;
	gn::ingest::IngestStop stop() override { return answer; }
	void after_done(gn::ingest::IngestAfterStep step, const gn::ingest::IngestAfterCounts& counts) override {
		lines.push_back(std::to_string(static_cast<int>(step)) + " " + std::to_string(counts.a) + " " + std::to_string(counts.b));
	}
	void after_failed(gn::ingest::IngestAfterStep step, std::string_view kind) override { lines.push_back(std::to_string(static_cast<int>(step)) + " " + std::string(kind)); }
};

}

GN_TEST("tells the follower what each step did, and stops between steps when cancelled") {
	bool broken = false;
	IngestQuestionHook hook({
		.generate = [&] {
			if (broken) throw std::runtime_error("no model");
			return two_created();
		},
		.sweep_ended_sessions = [] { return QuestionSweepResult{ .discarded = 4 }; },
		.prune_query_log = [&](std::int64_t) -> std::int64_t {
			if (broken) throw std::runtime_error("locked");
			return 3;
		},
		.retention_days = 30,
		.relay = [] { return RelayRunCounts{ .asked = 1, .answered = 2 }; },
		.outcome_followups = [&]() -> OutcomeFollowupCounts {
			if (broken) throw std::runtime_error("down");
			return { .asked = 5, .recorded = 0 };
		},
		.warning_sink = [](const std::string&) {},
		.outcome_proposals = [] { return OutcomeProposalCounts{ .proposed = 6 }; },
	});
	Steps steps;
	(void)hook.on_run_completed("completed", &steps);
	GN_CHECK(steps.lines == (std::vector<std::string>{ "1 3 4", "2 2 1", "3 6 5" }));
	broken = true;
	steps.lines.clear();
	GN_CHECK_THROWS_WITH(hook.on_run_completed("completed", &steps), std::runtime_error, "no model");
	GN_CHECK(steps.lines == (std::vector<std::string>{ "1 store-failed", "2 generation-unavailable", "3 notice-failed" }));
	steps.lines.clear();
	steps.answer = gn::ingest::IngestStop::cancelled;
	(void)hook.on_run_completed("completed", &steps);
	GN_CHECK(steps.lines == (std::vector<std::string>{ "1 store-failed" }));
}

GN_TEST("prunes, sweeps, generates, relays and follows up in that order") {
	std::vector<std::string> calls;
	gn::test::Warnings warnings;
	IngestQuestionHook hook({
		.generate = [&] { calls.emplace_back("generate"); return two_created(); },
		.sweep_ended_sessions = [&] { calls.emplace_back("sweep"); return QuestionSweepResult{}; },
		.prune_query_log = [&](std::int64_t days) { calls.push_back("prune " + std::to_string(days)); return std::int64_t{ 3 }; },
		.retention_days = 30,
		.relay = [&] { calls.emplace_back("relay"); return RelayRunCounts{ .asked = 1, .answered = 2 }; },
		.outcome_followups = [&] { calls.emplace_back("followups"); return OutcomeFollowupCounts{ .asked = 0, .recorded = 0 }; },
		.warning_sink = warnings.sink(),
	});
	const auto questions = hook.on_run_completed("completed-with-errors", nullptr);
	GN_CHECK(questions == (gn::ingest::IngestRunQuestions{ .created = 2, .open_count = 4 }));
	GN_CHECK(calls == (std::vector<std::string>{ "prune 30", "sweep", "generate", "relay", "followups" }));
	GN_CHECK(warnings.messages() == (std::vector<std::string>{ "[query-log] deleted 3 entries past 30 days", "[questions] Discord: asked 1, answered 2" }));
}

GN_TEST("still relays and follows up when generation fails, then rethrows") {
	std::vector<std::string> calls;
	IngestQuestionHook hook({
		.generate = [&]() -> QuestionGenerationResult { throw std::runtime_error("question backend unavailable"); },
		.sweep_ended_sessions = {},
		.prune_query_log = {},
		.retention_days = std::nullopt,
		.relay = [&] { calls.emplace_back("relay"); return RelayRunCounts{}; },
		.outcome_followups = [&] { calls.emplace_back("followups"); return OutcomeFollowupCounts{}; },
		.warning_sink = [](const std::string&) {},
	});
	GN_CHECK_THROWS_WITH(hook.on_run_completed("completed", nullptr), std::runtime_error, "question backend unavailable");
	GN_CHECK(calls == (std::vector<std::string>{ "relay", "followups" }));
}

GN_TEST("keeps generating when pruning, sweeping, relaying or following up fails") {
	gn::test::Warnings warnings;
	IngestQuestionHook hook({
		.generate = [] { return two_created(); },
		.sweep_ended_sessions = []() -> QuestionSweepResult { throw std::runtime_error("Concordia down"); },
		.prune_query_log = [](std::int64_t) -> std::int64_t { throw std::runtime_error("locked"); },
		.retention_days = 7,
		.relay = []() -> RelayRunCounts { throw std::runtime_error("Discord down"); },
		.outcome_followups = []() -> OutcomeFollowupCounts { throw std::runtime_error("outcome down"); },
		.warning_sink = warnings.sink(),
	});
	GN_CHECK_EQ(hook.on_run_completed("completed", nullptr).created, std::int64_t{ 2 });
	GN_CHECK(warnings.messages() == (std::vector<std::string>{
		"[query-log] retention delete failed after ingest: locked",
		"[questions] ended-session sweep failed: Concordia down",
		"[questions] Discord relay failed: Discord down",
		"[outcome] follow-up relay failed: outcome down",
	}));
}

GN_TEST("does not prune without a retention period and requires a generator") {
	bool pruned = false;
	IngestQuestionHook hook({
		.generate = [] { return QuestionGenerationResult{}; },
		.sweep_ended_sessions = {},
		.prune_query_log = [&](std::int64_t) { pruned = true; return std::int64_t{ 0 }; },
		.retention_days = std::nullopt,
		.relay = {},
		.outcome_followups = {},
		.warning_sink = [](const std::string&) {},
	});
	(void)hook.on_run_completed("completed", nullptr);
	GN_CHECK(!pruned);
	GN_CHECK_THROWS_WITH(IngestQuestionHook({ .generate = {}, .sweep_ended_sessions = {}, .prune_query_log = {}, .retention_days = std::nullopt,
		.relay = {}, .outcome_followups = {}, .warning_sink = {} }), std::invalid_argument, "requires generate");
}

GN_TEST("makes outcome proposals right before the follow-ups, and follows up even when proposing fails") {
	std::vector<std::string> calls;
	gn::test::Warnings warnings;
	bool broken = false;
	IngestQuestionHook hook({
		.generate = [] { return two_created(); },
		.sweep_ended_sessions = {},
		.prune_query_log = {},
		.retention_days = std::nullopt,
		.relay = [&] { calls.emplace_back("relay"); return RelayRunCounts{}; },
		.outcome_followups = [&] { calls.emplace_back("followups"); return OutcomeFollowupCounts{}; },
		.warning_sink = warnings.sink(),
		.outcome_proposals = [&] {
			calls.emplace_back("proposals");
			if (broken) throw std::runtime_error("no connection");
			return OutcomeProposalCounts{ .proposed = 1, .unknown = 2, .failed = 0 };
		},
	});
	(void)hook.on_run_completed("completed", nullptr);
	broken = true;
	(void)hook.on_run_completed("completed", nullptr);
	GN_CHECK(calls == (std::vector<std::string>{ "relay", "proposals", "followups", "relay", "proposals", "followups" }));
	GN_CHECK(warnings.messages() == (std::vector<std::string>{ "[outcome] proposals: proposed 1, unknown 2, failed 0", "[outcome] proposal run failed: no connection" }));
}

GN_TEST_MAIN()
