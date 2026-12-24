// Domain: judgment-outcome
//行動ログからの案の保存・確定・当たり具合と、案づくりの全体 (偽の Memoria と偽の Ollama、spec/feature/outcome-lifelog.md §5〜§10、W4c)
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "cards/card_discarded_error.hpp"
#include "cards/card_not_found_error.hpp"
#include "cards/pg_card_repository.hpp"
#include "check.hpp"
#include "config/errors.hpp"
#include "domain/validation_error.hpp"
#include "outcome/fake_lifelog.hpp"
#include "outcome/lifelog/create_outcome_proposer.hpp"
#include "outcome/outcome_proposal_error.hpp"
#include "outcome/outcome_proposal_service.hpp"
#include "outcome/pg_outcome_followup_repository.hpp"
#include "pg_migrated_session.hpp"
#include "text/ascii_integer.hpp"
#include "text/js_date.hpp"

using namespace gn::outcome;
using gn::test::FakeLifelogServices;

namespace {

constexpr std::int64_t DAY = 24LL * 60 * 60 * 1'000;
constexpr std::int64_t NOW = 1'796'126'400'000LL;	//2026-12-01T12:00:00Z

std::string day_of(std::int64_t epoch_ms) { return gn::text::iso_date_of_day(gn::text::local_day_number(static_cast<double>(epoch_ms))); }

gn::domain::CreateCardInput card_input(const std::string& name) {
	gn::domain::CreateCardInput in;
	in.domain = "work";
	in.visibility = "sensitive";
	in.situation = "Releasing " + name;
	in.judgment = "Ship behind a feature flag";
	in.rationale = "rollback is cheap";
	in.confidence = 0.8;
	in.source_ref = "ref-" + name;
	in.source_tier = 1;
	return in;
}

struct Fixture : gn::test::PgMigratedSession {
	std::int64_t now = NOW;
	std::int64_t created_at = NOW - 15 * DAY;
	std::string next_id;
	gn::cards::PgCardRepository cards{ session, { [this] { return next_id; }, [this] { return created_at; } } };
	PgOutcomeProposalRepository proposals{ session, [this] { return now; } };
	OutcomeProposalService service{ session, [this] { return now; } };
	PgCardOutcomeRepository outcomes{ session, [this] { return now; } };
	FakeLifelogServices services;
	std::vector<std::string> warnings;

	std::string card(const std::string& id, std::int64_t days_ago = 15) {
		next_id = id;
		created_at = NOW - days_ago * DAY;
		return cards.create(card_input(id)).id;
	}

	bool propose(const std::string& card_id, const std::string& verdict = "match") {
		gn::domain::OutcomeProposalDraft draft;
		draft.card_id = card_id;
		draft.verdict = verdict;
		draft.adopted_decision = "案の判断";
		draft.actual_result = "案の結果";
		draft.evidence.push_back({ .kind = "git_commit", .date = "2026-11-20", .memoria_id = "11" });
		draft.evidence.push_back({ .kind = "work_time", .date = "2026-11-21", .memoria_id = std::nullopt });
		draft.skipped_kinds.emplace_back("meal");
		draft.confidence = 0.75;
		draft.model = "local-model";
		return proposals.save(draft);
	}

	gn::config::GeniusConfig config() const {
		gn::config::GeniusConfig config;
		config.embedding.base_url = gn::test::FAKE_OLLAMA;
		config.embedding.model = "bge-m3";
		config.distill.backend = "claude-cli";	//個人の蒸留は claude-cli でも、行動ログの判定は Ollama だけ
		config.sources.memoria_base_url = gn::test::FAKE_MEMORIA;
		config.outcome.followup_delay_days = 14;
		config.outcome.followup_window_days = 7;
		config.outcome.max_per_run = 3;
		config.outcome.lifelog.enabled = true;
		config.outcome.lifelog.model = "local-model";
		config.outcome.lifelog.max_evidence = 30;
		config.outcome.lifelog.min_similarity = 0.35;
		return config;
	}

	std::unique_ptr<OutcomeProposer> proposer(const gn::config::GeniusConfig& with) {
		return create_outcome_proposer(with, *pool,
			{ .fetch = services.fetch(), .clock = [this] { return now; }, .warning_sink = [this](const std::string& message) { warnings.push_back(message); } });
	}

	std::int64_t rows(const std::string& table) { return gn::text::parse_ascii_integer<std::int64_t>(session.query("SELECT COUNT(*) FROM " + table).at(0).at(0).value()).value(); }
};

gn::domain::OutcomeProposalDecision decision(const std::string& action, const std::string& via = "api") { return { .action = action, .by = "neco", .via = via }; }

std::string verdict_json(const std::string& verdict, const std::string& evidence) {
	return R"({"verdict":")" + verdict + R"(","adoptedDecision":"フラグの後ろで出した","actualResult":"そのまま出せた","evidence":)" + evidence + R"(,"confidence":0.8})";
}

}

GN_TEST("stores a proposal without any log text and confirms it into an outcome") {
	Fixture f;
	const std::string id = f.card("card-1");
	GN_CHECK(f.propose(id));
	const auto stored = f.service.get(id);
	GN_CHECK(stored.has_value());
	GN_CHECK_EQ(stored->status, std::string("proposed"));
	GN_CHECK_EQ(stored->evidence.size(), std::size_t{ 2 });
	GN_CHECK(stored->evidence[0].memoria_id == std::optional<std::string>("11") && !stored->evidence[1].memoria_id.has_value());
	GN_CHECK_EQ(stored->skipped_kinds.at(0), std::string("meal"));
	GN_CHECK_EQ(stored->created_at, NOW);
	GN_CHECK_EQ(*f.session.query("SELECT evidence FROM card_outcome_proposals").at(0).at(0),
		std::string(R"([{"kind":"git_commit","date":"2026-11-20","memoriaId":"11"},{"kind":"work_time","date":"2026-11-21","memoriaId":null}])"));
	//人が確定するまで outcome ではない
	GN_CHECK(!f.outcomes.get(id).has_value());

	f.now += 1;
	const auto result = f.service.decide(id, decision("confirm", "cli"));
	GN_CHECK_EQ(result.proposal.status, std::string("confirmed"));
	GN_CHECK(result.proposal.decided_verdict == std::optional<std::string>("match"));
	GN_CHECK(result.proposal.decided_by == std::optional<std::string>("neco"));
	GN_CHECK(result.proposal.decided_at == std::optional<std::int64_t>(NOW + 1));
	const auto outcome = f.outcomes.get(id);
	GN_CHECK(outcome.has_value() && outcome == result.outcome);
	GN_CHECK_EQ(outcome->adopted_decision, std::string("案の判断"));
	GN_CHECK_EQ(outcome->recorded_via, std::string("cli"));
	GN_CHECK_EQ(outcome->recorded_by, std::string("neco"));
	//決まった案は二重に確定できず、作り直しもされない
	GN_CHECK_THROWS_WITH(f.service.decide(id, decision("reject")), OutcomeProposalConflictError, "already confirmed");
	GN_CHECK(!f.propose(id, "mismatch"));
}

GN_TEST("correct records what the person wrote, reject leaves the outcome empty") {
	Fixture f;
	const std::string corrected = f.card("card-1");
	const std::string reworded = f.card("card-2");
	const std::string rejected = f.card("card-3");
	const std::string waiting = f.card("card-4");
	for (const std::string& id : { corrected, reworded, rejected, waiting }) GN_CHECK(f.propose(id));

	auto change = decision("correct", "ui");
	change.verdict = "mismatch";
	change.adopted_decision = " 延期した ";
	change.actual_result = "1 週間遅れた";
	const auto result = f.service.decide(corrected, change);
	GN_CHECK_EQ(result.proposal.status, std::string("rejected"));
	GN_CHECK(result.proposal.decided_verdict == std::optional<std::string>("mismatch"));
	GN_CHECK_EQ(f.outcomes.get(corrected)->adopted_decision, std::string("延期した"));
	GN_CHECK_EQ(f.outcomes.get(corrected)->verdict, std::string("mismatch"));

	change.verdict = "match";
	(void)f.service.decide(reworded, change);

	const auto dropped = f.service.decide(rejected, decision("reject"));
	GN_CHECK(!dropped.outcome.has_value() && !dropped.proposal.decided_verdict.has_value());
	GN_CHECK(!f.outcomes.get(rejected).has_value());

	//文だけ直した案の verdict は当たっていたので confirmed に数える
	GN_CHECK(f.service.stats() == (gn::domain::OutcomeProposalStats{ .proposed = 1, .confirmed = 1, .corrected = 1, .rejected = 1, .unknown = 0 }));
	GN_CHECK_EQ(f.service.list("proposed", 50, 0).size(), std::size_t{ 1 });
	GN_CHECK_EQ(f.service.list(std::nullopt, 50, 0).size(), std::size_t{ 4 });
	GN_CHECK_EQ(f.service.list("rejected", 1, 1).size(), std::size_t{ 1 });
	//捨てた案は、カードを指して作り直せる
	GN_CHECK(f.propose(rejected, "mismatch"));
	GN_CHECK_EQ(f.service.get(rejected)->status, std::string("proposed"));
}

GN_TEST("refuses a decision that is outside the vocabulary, incomplete, or would overwrite a person's outcome") {
	Fixture f;
	const std::string id = f.card("card-1");
	GN_CHECK_THROWS_WITH(f.service.decide("absent", decision("confirm")), gn::cards::CardNotFoundError, "absent");
	GN_CHECK_THROWS_WITH(f.service.decide(id, decision("confirm")), OutcomeProposalConflictError, "no outcome proposal");
	GN_CHECK(f.propose(id));
	GN_CHECK_THROWS_WITH(f.service.decide(id, decision("confirm", "email")), gn::domain::ValidationError, "via is outside the vocabulary");
	GN_CHECK_THROWS_WITH(f.service.decide(id, decision("approve")), gn::domain::ValidationError, "action is outside the vocabulary");
	GN_CHECK_THROWS_WITH(f.service.decide(id, decision("correct")), gn::domain::ValidationError, "verdict must not be empty");
	auto partial = decision("correct");
	partial.verdict = "match";
	partial.actual_result = "r";
	GN_CHECK_THROWS_WITH(f.service.decide(id, partial), gn::domain::ValidationError, "adoptedDecision must not be empty");
	auto extra = decision("confirm");
	extra.actual_result = "別の結果";
	GN_CHECK_THROWS_WITH(f.service.decide(id, extra), gn::domain::ValidationError, "takes no verdict");
	auto anonymous = decision("confirm");
	anonymous.by = "  ";
	GN_CHECK_THROWS_WITH(f.service.decide(id, anonymous), gn::domain::ValidationError, "by must not be empty");
	GN_CHECK_THROWS_WITH(f.service.list("done", 10, 0), gn::domain::ValidationError, "status is outside the vocabulary");

	(void)f.outcomes.upsert(id, { .adopted_decision = "手で", .actual_result = "書いた", .verdict = "mismatch", .recorded_by = "neco" }, "ui");
	GN_CHECK_THROWS_WITH(f.service.decide(id, decision("confirm")), OutcomeProposalConflictError, "already has an outcome");
	GN_CHECK_EQ(f.outcomes.get(id)->actual_result, std::string("書いた"));
	GN_CHECK_EQ(f.service.get(id)->status, std::string("proposed"));
}

GN_TEST("proposes an outcome from the activity log using only loopback calls and local models") {
	Fixture f;
	const std::string id = f.card("card-1");
	const std::int64_t created = NOW - 15 * DAY;
	f.services.near_words = { "feature flag", "Ship" };
	f.services.memoria["/api/activity/events?date=" + day_of(created + 2 * DAY)] =
		R"({"items":[{"id":41,"kind":"git_commit","content":"Ship the release SECRET-COMMIT"},{"id":42,"kind":"discord_message","content":"SECRET-CHAT"}]})";
	f.services.memoria["/api/meals"] = R"({"meals":[{"id":7,"eaten_at":")" + day_of(created + DAY) + R"(T12:00","description":"SECRET-MEAL"}]})";
	std::string prompt;
	f.services.chat = [&](const std::string& body) {
		prompt = body;
		//番号は日付の順: 1 = 食事、2 = コミット、3 = Discord
		return verdict_json("match", "[2]");
	};

	GN_CHECK(f.proposer(f.config())->run() == (OutcomeProposerCounts{ .proposed = 1, .unknown = 0, .failed = 0 }));

	const auto proposal = f.service.get(id);
	GN_CHECK(proposal.has_value());
	GN_CHECK_EQ(proposal->verdict, std::string("match"));
	GN_CHECK_EQ(proposal->adopted_decision, std::string("フラグの後ろで出した"));
	GN_CHECK_EQ(proposal->model, std::string("local-model"));
	GN_CHECK_EQ(proposal->evidence.size(), std::size_t{ 1 });
	GN_CHECK(proposal->evidence[0] == (gn::domain::OutcomeEvidence{ .kind = "git_commit", .date = day_of(created + 2 * DAY), .memoria_id = "41" }));
	GN_CHECK(std::ranges::find(proposal->skipped_kinds, "game") != proposal->skipped_kinds.end());
	GN_CHECK(!f.outcomes.get(id).has_value());

	//受け入れ条件 (§10): 行動ログの行き先は loopback の Memoria と Ollama だけ。claude-cli は起こさない
	for (const auto& call : f.services.calls) {
		GN_CHECK(call.url.starts_with(gn::test::FAKE_MEMORIA) || call.url.starts_with(gn::test::FAKE_OLLAMA));
	}
	GN_CHECK(prompt.find("SECRET-COMMIT") != std::string::npos);
	GN_CHECK(prompt.find("SECRET-CHAT") == std::string::npos);
	//本文は DB のどこにも残らない (埋め込みの記憶にも)
	const std::string dump = *f.session.query(
		"SELECT (SELECT string_agg(p::text, '') FROM card_outcome_proposals p) || (SELECT string_agg(a::text, '') FROM card_outcome_proposal_attempts a)").at(0).at(0);
	GN_CHECK(dump.find("SECRET") == std::string::npos);
	GN_CHECK_EQ(f.rows("embedding_cache"), std::int64_t{ 0 });
	//もう案のあるカードは次の回で作り直さない
	const std::size_t calls = f.services.calls.size();
	GN_CHECK(f.proposer(f.config())->run() == OutcomeProposerCounts{});
	GN_CHECK_EQ(f.services.calls.size(), calls);
}

GN_TEST("leaves unrelated or undecidable logs as unknown and does not repeat them") {
	Fixture f;
	const std::string far = f.card("card-far", 16);
	const std::string undecided = f.card("card-near", 15);
	const std::int64_t created = NOW - 15 * DAY;
	f.services.near_words = { "card-near", "Ship" };
	//card-far の期間には近い出来事が無い (LLM を呼ばない)
	f.services.memoria["/api/activity/events?date=" + day_of(created - DAY)] = R"({"items":[{"id":1,"kind":"git_commit","content":"unrelated work"}]})";
	f.services.memoria["/api/activity/events?date=" + day_of(created + 14 * DAY)] = R"({"items":[{"id":2,"kind":"git_commit","content":"Ship something"}]})";
	int asked = 0;
	f.services.chat = [&](const std::string&) {
		++asked;
		return std::string(R"({"verdict":"unknown"})");
	};
	GN_CHECK(f.proposer(f.config())->run() == (OutcomeProposerCounts{ .proposed = 0, .unknown = 2, .failed = 0 }));
	GN_CHECK_EQ(asked, 1);
	GN_CHECK(!f.service.get(far).has_value() && !f.service.get(undecided).has_value());
	GN_CHECK_EQ(f.rows("card_outcomes"), std::int64_t{ 0 });
	GN_CHECK_EQ(f.service.stats().unknown, std::int64_t{ 2 });
	GN_CHECK(f.proposer(f.config())->run() == OutcomeProposerCounts{});

	//カードを指せば、もう 1 度だけ見られる。案ができれば unknown の数から外れる
	f.services.chat = [](const std::string&) { return verdict_json("mismatch", "[1]"); };
	GN_CHECK_EQ(f.proposer(f.config())->propose(undecided)->verdict, std::string("mismatch"));
	GN_CHECK_EQ(f.service.stats().unknown, std::int64_t{ 1 });
}

GN_TEST("counts a failed card, picks it up again later behind untried ones, and never leaks the response") {
	Fixture f;
	const std::string first = f.card("card-1", 17);
	f.services.near_words = { "Ship" };
	f.services.memoria_status["/api/activity/apps"] = 503;
	GN_CHECK(f.proposer(f.config())->run() == (OutcomeProposerCounts{ .proposed = 0, .unknown = 0, .failed = 1 }));
	GN_CHECK_EQ(f.warnings.at(0), std::string("[outcome] failed to propose an outcome for card card-1: Memoria GET /api/activity/apps returned HTTP 503"));
	const auto attempt = f.session.query("SELECT result, error_type FROM card_outcome_proposal_attempts");
	GN_CHECK_EQ(*attempt.at(0).at(0), std::string("failed"));
	GN_CHECK(attempt.at(0).at(1)->find("LifelogReadError") != std::string::npos);

	const std::string second = f.card("card-2", 15);
	//「結果は?」を訊き終えたカードも、案づくりに失敗していれば対象に残る
	PgOutcomeFollowupRepository(f.session, [&f] { return f.now; }).mark_asked(first, "101");
	const auto targets = f.proposals.list_targets({ .decided_from = NOW - 21 * DAY, .decided_to = NOW - 14 * DAY }, 10);
	GN_CHECK_EQ(targets.size(), std::size_t{ 2 });
	GN_CHECK_EQ(targets[0].id, second);
	GN_CHECK_EQ(targets[1].id, first);

	f.services.memoria_status.clear();
	f.services.memoria["/api/activity/events?date=" + day_of(NOW - 14 * DAY)] = R"({"items":[{"id":2,"kind":"git_commit","content":"Ship it"}]})";
	f.services.chat = [](const std::string&) { return std::string("not json"); };
	GN_CHECK(f.proposer(f.config())->run(1) == (OutcomeProposerCounts{ .proposed = 0, .unknown = 0, .failed = 1 }));
	GN_CHECK(f.warnings.back().find("card-2") != std::string::npos && f.warnings.back().find("not json") == std::string::npos);
	f.services.chat = [](const std::string&) { return verdict_json("match", "[1]"); };
	GN_CHECK(f.proposer(f.config())->run() == (OutcomeProposerCounts{ .proposed = 2, .unknown = 0, .failed = 0 }));
}

GN_TEST("targets only active cards inside the follow-up window without an outcome") {
	Fixture f;
	(void)f.card("too-old", 30);
	(void)f.card("too-new", 10);
	const std::string answered = f.card("answered", 16);
	const std::string retired = f.card("retired", 16);
	const std::string due = f.card("due", 15);
	(void)f.outcomes.upsert(answered, { .adopted_decision = "a", .actual_result = "r", .verdict = "match", .recorded_by = "neco" }, "api");
	f.session.execute("UPDATE clone_cards SET retired_at = 1, retired_reason = 'feedback' WHERE id = $1", { retired });
	const auto targets = f.proposals.list_targets({ .decided_from = NOW - 21 * DAY, .decided_to = NOW - 14 * DAY }, 10);
	GN_CHECK_EQ(targets.size(), std::size_t{ 1 });
	GN_CHECK_EQ(targets[0].id, due);
	GN_CHECK_THROWS_WITH(f.proposals.list_targets({}, 0), std::out_of_range, "positive integer");

	const auto proposer = f.proposer(f.config());
	GN_CHECK_THROWS_WITH(proposer->propose("absent"), gn::cards::CardNotFoundError, "absent");
	GN_CHECK_THROWS_WITH(proposer->propose(answered), OutcomeProposalConflictError, "already has an outcome");
	f.session.execute("UPDATE clone_cards SET discarded_at = 1, discard_reason = 'ended-session' WHERE id = $1", { due });
	GN_CHECK_THROWS_WITH(proposer->propose(due), gn::cards::CardDiscardedError, "discarded");
}

GN_TEST("keeps the person's outcome when it is written while the proposal is being made") {
	Fixture f;
	const std::string id = f.card("card-1");
	f.services.near_words = { "Ship" };
	f.services.memoria["/api/activity/events?date=" + day_of(NOW - 14 * DAY)] = R"({"items":[{"id":2,"kind":"git_commit","content":"Ship it"}]})";
	f.services.chat = [&](const std::string&) {
		(void)f.outcomes.upsert(id, { .adopted_decision = "手で", .actual_result = "書いた", .verdict = "mismatch", .recorded_by = "neco" }, "ui");
		return verdict_json("match", "[1]");
	};
	(void)f.proposer(f.config())->run();
	GN_CHECK(!f.service.get(id).has_value());
	GN_CHECK_EQ(f.outcomes.get(id)->actual_result, std::string("書いた"));
	GN_CHECK(f.warnings.back().find("a person already recorded its outcome") != std::string::npos);
}

GN_TEST("says why it is disabled, and refuses destinations outside this machine") {
	Fixture f;
	auto off = f.config();
	off.outcome.lifelog.enabled = false;
	GN_CHECK(f.proposer(off) == nullptr);
	GN_CHECK(f.warnings.back().find("outcome.lifelog.enabled is false") != std::string::npos);
	auto no_memoria = f.config();
	no_memoria.sources.memoria_base_url.reset();
	GN_CHECK(f.proposer(no_memoria) == nullptr);
	GN_CHECK(f.warnings.back().find("sources.memoriaBaseUrl is null") != std::string::npos);
	auto remote_memoria = f.config();
	remote_memoria.sources.memoria_base_url = "https://memoria.invalid";
	GN_CHECK_THROWS_WITH(f.proposer(remote_memoria), gn::config::ConfigError, "loopback host");
	auto remote_ollama = f.config();
	remote_ollama.embedding.base_url = "https://ollama.invalid";
	GN_CHECK_THROWS_WITH(f.proposer(remote_ollama), gn::config::ConfigError, "loopback host");
	GN_CHECK(f.services.calls.empty());
}

GN_TEST_MAIN()
