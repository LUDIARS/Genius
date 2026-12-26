// Domain: judgment-outcome
//test/outcome/outcome-followup.test.ts の OutcomeFollowupRelay の部分の移植 (PostgreSQL 版の記録で組む、W4b-3b)
//  返信の読み方・窓・文面は outcome_followup_test.cpp、配信の記録は pg_outcome_followup_test.cpp
#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "cards/pg_card_repository.hpp"
#include "check.hpp"
#include "outcome/card_outcome_service.hpp"
#include "outcome/outcome_followup_relay.hpp"
#include "outcome/outcome_proposal_service.hpp"
#include "outcome/pg_card_outcome_repository.hpp"
#include "outcome/pg_outcome_followup_repository.hpp"
#include "pg_migrated_session.hpp"
#include "questions/ingest_question_hook.hpp"

using namespace gn::outcome;

namespace {

constexpr std::int64_t DAY = 24LL * 60 * 60 * 1'000;
const std::string DECIDER = "1234567890";
int ref_seq = 0;

gn::domain::CreateCardInput input() {
	gn::domain::CreateCardInput in;
	in.domain = "work";
	in.visibility = "public";
	in.situation = "A secret situation that must not leave";
	in.judgment = "Ship behind a feature flag";
	in.rationale = "A secret rationale that must not leave";
	in.confidence = 0.8;
	in.source_ref = "C:/private/path-" + std::to_string(++ref_seq) + ".md";
	in.source_tier = 1;
	return in;
}

struct FakeChannel final : gn::questions::GeniusChatChannel {
	std::vector<std::string> posted;
	std::vector<gn::questions::ConcordiaChatMessage> next_replies;

	std::string post(const std::string& text) override {
		posted.push_back(text);
		return std::to_string(100 + posted.size());
	}
	std::vector<gn::questions::ConcordiaChatMessage> replies(std::int64_t) override { return next_replies; }
};

//判断日: 30 日前 (窓の外) / 16・15 日前 (対象) / 10 日前 (まだ早い)。TS の beforeEach と同じ
struct Fixture : gn::test::PgMigratedSession {
	int id = 0;
	std::int64_t created_at = 0;
	std::int64_t now = 100 * DAY;
	gn::cards::PgCardRepository cards{ session, { [this] { return "card-" + std::to_string(++id); }, [this] { return created_at; } } };
	PgOutcomeFollowupRepository followups{ session, [this] { return now; } };
	PgCardOutcomeRepository outcome_repository{ session, [this] { return now; } };
	CardOutcomeService outcomes{ cards, outcome_repository };
	std::shared_ptr<FakeChannel> channel = std::make_shared<FakeChannel>();
	std::vector<std::string> warnings;

	Fixture() {
		for (const std::int64_t days_ago : { 30, 16, 15, 10 }) {
			created_at = 100 * DAY - days_ago * DAY;
			cards.create(input());
		}
	}

	gn::questions::ConcordiaChatMessage reply(std::int64_t in_reply_to, std::string text, std::optional<std::string> author = DECIDER) {
		return { .id = 900 + static_cast<std::int64_t>(channel->next_replies.size()), .channel = "genius", .author_label = "neco", .ts = 1,
			.text = std::move(text), .in_reply_to = in_reply_to, .discord_user_id = std::move(author) };
	}

	OutcomeFollowupRelay relay(std::optional<std::string> decider = DECIDER) {
		return OutcomeFollowupRelay({
			.channel = channel,
			.followups = {
				.list_due = [this](const FollowupWindow& window, std::int64_t limit) { return followups.list_due(window, limit); },
				.mark_asked = [this](const std::string& card_id, const std::string& message_id) { followups.mark_asked(card_id, message_id); },
				.find_by_discord_message_id = [this](const std::string& message_id) { return followups.find_by_discord_message_id(message_id); },
				.mark_answered = [this](const std::string& card_id) { followups.mark_answered(card_id); },
				.earliest_outstanding_asked_at = [this] { return followups.earliest_outstanding_asked_at(); },
			},
			.card_by_id = [this](const std::string& card_id) { return cards.get_by_id(card_id); },
			.record_outcome = [this](const std::string& card_id, const gn::domain::RecordOutcomeInput& in, const std::string& via) {
				(void)outcomes.record(card_id, in, via);
			},
			.delay_days = 14,
			.window_days = 7,
			.max_per_run = 2,
			.decider_discord_user_id = std::move(decider),
			.clock = [this] { return now; },
			.warning_sink = [this](const std::string& message) { warnings.push_back(message); },
		});
	}

	bool warned(const std::string& needle) const {
		for (const auto& warning : warnings) {
			if (warning.find(needle) != std::string::npos) return true;
		}
		return false;
	}
};

}

GN_TEST("asks once per due card and records the decider's reply as an outcome") {
	Fixture f;
	const OutcomeFollowupRelayResult first = f.relay().run();
	const std::string due1 = "card-" + std::to_string(f.id - 2);
	const std::string due2 = "card-" + std::to_string(f.id - 1);

	GN_CHECK(first == (OutcomeFollowupRelayResult{ .asked = 2, .recorded = 0 }));
	GN_CHECK(f.channel->posted[0].find(due1) != std::string::npos);
	GN_CHECK(f.channel->posted[1].find(due2) != std::string::npos);

	f.channel->next_replies = {
		f.reply(101, "不一致\n1 週間遅れた\n採用: レビューを待った"),
	};
	f.channel->next_replies.push_back(f.reply(102, "一致 そのまま出せた", "someone-else"));
	f.channel->next_replies.push_back(f.reply(555, "一致 unrelated message"));
	GN_CHECK(f.relay().run() == (OutcomeFollowupRelayResult{ .asked = 0, .recorded = 1 }));

	const auto recorded = f.outcomes.get(due1);
	GN_CHECK(recorded.has_value());
	GN_CHECK_EQ(recorded->verdict, std::string("mismatch"));
	GN_CHECK_EQ(recorded->adopted_decision, std::string("レビューを待った"));
	GN_CHECK_EQ(recorded->actual_result, std::string("1 週間遅れた"));
	GN_CHECK_EQ(recorded->recorded_by, DECIDER);
	GN_CHECK_EQ(recorded->recorded_via, std::string("discord"));
	GN_CHECK(!f.outcomes.get(due2).has_value());
	GN_CHECK(f.warned("non-decider"));
	GN_CHECK(!f.warned("someone-else"));
	//回答済みは取り込み直さない。訊いたカードは二度と訊かない
	f.channel->next_replies = { f.reply(101, "一致 上書きしない") };
	GN_CHECK(f.relay().run() == (OutcomeFollowupRelayResult{ .asked = 0, .recorded = 0 }));
	GN_CHECK_EQ(f.outcomes.get(due1)->verdict, std::string("mismatch"));
}

GN_TEST("leaves unreadable replies open so a corrected reply is picked up later") {
	Fixture f;
	(void)f.relay().run();
	const std::string due1 = "card-" + std::to_string(f.id - 2);
	f.channel->next_replies = { f.reply(101, "たぶん良かった") };
	GN_CHECK_EQ(f.relay().run().recorded, std::int64_t{ 0 });
	GN_CHECK(f.warned("could not read"));

	f.channel->next_replies = { f.reply(101, "一致\n問題なし") };
	GN_CHECK_EQ(f.relay().run().recorded, std::int64_t{ 1 });
	GN_CHECK_EQ(f.outcomes.get(due1)->verdict, std::string("match"));
}

GN_TEST("does not ask about cards that already have an outcome, and ingests nothing without a decider") {
	Fixture f;
	(void)f.outcomes.record("card-" + std::to_string(f.id - 2), { .adopted_decision = "a", .actual_result = "r", .verdict = "match", .recorded_by = "neco" }, "api");

	GN_CHECK(f.relay(std::nullopt).run() == (OutcomeFollowupRelayResult{ .asked = 1, .recorded = 0 }));
	GN_CHECK(f.warned("deciderDiscordUserId is unset"));
}

GN_TEST("is run by the ingest hook independently of the question relay") {
	Fixture f;
	auto relay = f.relay();
	std::vector<std::string> messages;
	gn::questions::IngestQuestionHook hook({
		.generate = [] { return gn::questions::QuestionGenerationResult{}; },
		.sweep_ended_sessions = {},
		.prune_query_log = {},
		.retention_days = std::nullopt,
		.relay = []() -> gn::questions::RelayRunCounts { throw std::runtime_error("question relay down"); },
		.outcome_followups = [&relay] {
			const OutcomeFollowupRelayResult result = relay.run();
			return gn::questions::OutcomeFollowupCounts{ .asked = result.asked, .recorded = result.recorded };
		},
		.warning_sink = [&messages](const std::string& message) { messages.push_back(message); },
	});

	(void)hook.on_run_completed("completed", nullptr);

	GN_CHECK(std::find(messages.begin(), messages.end(), "[outcome] follow-ups: asked 2, recorded 0") != messages.end());
	GN_CHECK_EQ(f.channel->posted.size(), std::size_t{ 2 });
}

//C++ 版で足したケース: 行動ログからの案 (spec/feature/outcome-lifelog.md §6.2、W4c)

namespace {

//案の口を足した relay。TS から移したケースは案の口なし (Node 版と同じ動き) で動かす
OutcomeFollowupRelay relay_with_proposals(Fixture& f, OutcomeProposalService& service) {
	return OutcomeFollowupRelay({
		.channel = f.channel,
		.followups = {
			.list_due = [&f](const FollowupWindow& window, std::int64_t limit) { return f.followups.list_due(window, limit); },
			.mark_asked = [&f](const std::string& card_id, const std::string& message_id) { f.followups.mark_asked(card_id, message_id); },
			.find_by_discord_message_id = [&f](const std::string& message_id) { return f.followups.find_by_discord_message_id(message_id); },
			.mark_answered = [&f](const std::string& card_id) { f.followups.mark_answered(card_id); },
			.earliest_outstanding_asked_at = [&f] { return f.followups.earliest_outstanding_asked_at(); },
		},
		.card_by_id = [&f](const std::string& card_id) { return f.cards.get_by_id(card_id); },
		.record_outcome = [&f](const std::string& card_id, const gn::domain::RecordOutcomeInput& in, const std::string& via) { (void)f.outcomes.record(card_id, in, via); },
		.delay_days = 14,
		.window_days = 7,
		.max_per_run = 2,
		.decider_discord_user_id = DECIDER,
		.clock = [&f] { return f.now; },
		.warning_sink = [&f](const std::string& message) { f.warnings.push_back(message); },
		.proposals = OutcomeProposalPorts{
			.get = [&service](const std::string& card_id) { return service.get(card_id); },
			.decide = [&service](const std::string& card_id, const gn::domain::OutcomeProposalDecision& decision) { (void)service.decide(card_id, decision); },
		},
	});
}

void propose(Fixture& f, const std::string& card_id) {
	gn::domain::OutcomeProposalDraft draft;
	draft.card_id = card_id;
	draft.verdict = "match";
	draft.adopted_decision = "SECRET adopted";
	draft.actual_result = "SECRET result";
	draft.evidence.push_back({ .kind = "git_commit", .date = "1970-03-28", .memoria_id = "SECRET-ID" });
	draft.confidence = 0.8;
	draft.model = "local-model";
	GN_CHECK(PgOutcomeProposalRepository(f.session, [&f] { return f.now; }).save(draft));
}

}

GN_TEST("shows a proposal in the follow-up without its text, and 確定 records it") {
	Fixture f;
	OutcomeProposalService service(f.session, [&f] { return f.now; });
	propose(f, "card-2");
	GN_CHECK_EQ(relay_with_proposals(f, service).run().asked, std::int64_t{ 2 });
	GN_CHECK(f.channel->posted[0].find("案: 一致 (確からしさ 0.8)\n根拠: コミット 1 件 (03/28)") != std::string::npos);
	GN_CHECK(f.channel->posted[0].find("SECRET") == std::string::npos);
	GN_CHECK(f.channel->posted[1].find("案:") == std::string::npos);

	//案の無いカードへの「確定」は、推測で記録せずに読めない返信のまま残す
	f.channel->next_replies = { f.reply(101, "確定") };
	f.channel->next_replies.push_back(f.reply(102, "確定"));
	GN_CHECK_EQ(relay_with_proposals(f, service).run().recorded, std::int64_t{ 1 });
	GN_CHECK_EQ(f.outcomes.get("card-2")->actual_result, std::string("SECRET result"));
	GN_CHECK_EQ(f.outcomes.get("card-2")->recorded_via, std::string("discord"));
	GN_CHECK_EQ(service.get("card-2")->status, std::string("confirmed"));
	GN_CHECK(!f.outcomes.get("card-3").has_value());
	GN_CHECK(f.warned("could not read the reply for card card-3"));
}

GN_TEST("却下 keeps the outcome empty and open, and the usual reply format corrects a proposal") {
	Fixture f;
	OutcomeProposalService service(f.session, [&f] { return f.now; });
	propose(f, "card-2");
	propose(f, "card-3");
	(void)relay_with_proposals(f, service).run();

	f.channel->next_replies = { f.reply(101, "却下") };
	f.channel->next_replies.push_back(f.reply(102, "不一致\n1 週間遅れた"));
	GN_CHECK_EQ(relay_with_proposals(f, service).run().recorded, std::int64_t{ 1 });
	GN_CHECK(!f.outcomes.get("card-2").has_value());
	GN_CHECK_EQ(service.get("card-2")->status, std::string("rejected"));
	GN_CHECK_EQ(f.outcomes.get("card-3")->verdict, std::string("mismatch"));
	GN_CHECK(service.get("card-3")->decided_verdict == std::optional<std::string>("mismatch"));

	//次の回も同じ「却下」が読まれるが、何も起きず警告も出ない。続けて書いた結果は記録する
	const std::size_t warnings = f.warnings.size();
	f.channel->next_replies = { f.reply(101, "却下") };
	f.channel->next_replies.push_back(f.reply(101, "一致\nそのまま出せた"));
	GN_CHECK_EQ(relay_with_proposals(f, service).run().recorded, std::int64_t{ 1 });
	GN_CHECK_EQ(f.warnings.size(), warnings);
	GN_CHECK_EQ(f.outcomes.get("card-2")->verdict, std::string("match"));
	GN_CHECK(service.stats() == (gn::domain::OutcomeProposalStats{ .proposed = 0, .confirmed = 0, .corrected = 1, .rejected = 1, .unknown = 0 }));
}

//C++ 版で足したケース: 投稿の失敗と返信の読み込みの失敗はほかを止めない

GN_TEST("keeps going when a follow-up fails to post or replies cannot be read") {
	Fixture f;
	struct FlakyChannel final : gn::questions::GeniusChatChannel {
		int posts = 0;
		std::string post(const std::string&) override {
			if (++posts == 1) throw std::runtime_error("Concordia rejected it");
			return "202";
		}
		std::vector<gn::questions::ConcordiaChatMessage> replies(std::int64_t) override { throw std::runtime_error("Concordia is down"); }
	};
	OutcomeFollowupRelay flaky({
		.channel = std::make_shared<FlakyChannel>(),
		.followups = {
			.list_due = [&f](const FollowupWindow& window, std::int64_t limit) { return f.followups.list_due(window, limit); },
			.mark_asked = [&f](const std::string& card_id, const std::string& message_id) { f.followups.mark_asked(card_id, message_id); },
			.find_by_discord_message_id = [&f](const std::string& message_id) { return f.followups.find_by_discord_message_id(message_id); },
			.mark_answered = [&f](const std::string& card_id) { f.followups.mark_answered(card_id); },
			.earliest_outstanding_asked_at = [&f] { return f.followups.earliest_outstanding_asked_at(); },
		},
		.card_by_id = [&f](const std::string& card_id) { return f.cards.get_by_id(card_id); },
		.record_outcome = [](const std::string&, const gn::domain::RecordOutcomeInput&, const std::string&) {},
		.delay_days = 14,
		.window_days = 7,
		.max_per_run = 2,
		.decider_discord_user_id = DECIDER,
		.clock = [&f] { return f.now; },
		.warning_sink = [&f](const std::string& message) { f.warnings.push_back(message); },
	});

	GN_CHECK(flaky.run() == (OutcomeFollowupRelayResult{ .asked = 1, .recorded = 0 }));
	GN_CHECK(f.warned("[outcome] failed to post the follow-up for card card-2: Concordia rejected it"));
	GN_CHECK(f.warned("[outcome] failed to read follow-up replies: Concordia is down"));
	//投稿に失敗したカードは訊いていない扱いのまま (次の回に訊く)
	const auto due = f.followups.list_due(followup_due_window(f.now, 14, 7), 10);
	GN_CHECK_EQ(due.size(), std::size_t{ 1 });
	GN_CHECK_EQ(due[0].id, std::string("card-2"));
	GN_CHECK_EQ(f.followups.find_by_discord_message_id("202")->card_id, std::string("card-3"));
}

GN_TEST_MAIN()
