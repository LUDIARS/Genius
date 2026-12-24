// Domain: judgment-outcome
//test/outcome/outcome-followup.test.ts の配信の記録の部分の移植 (PostgreSQL 版、W4b-1)
//  返信の読み方・窓・文面は outcome_followup_test.cpp。Discord への配信と取り込み (relay) は W4b-3 で移す
#include <string>

#include "cards/pg_card_repository.hpp"
#include "check.hpp"
#include "outcome/card_outcome_service.hpp"
#include "outcome/followup_window.hpp"
#include "outcome/pg_card_outcome_repository.hpp"
#include "outcome/pg_outcome_followup_repository.hpp"
#include "pg/errors.hpp"
#include "pg_migrated_session.hpp"

namespace {

constexpr std::int64_t DAY = 24LL * 60 * 60 * 1'000;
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

std::vector<std::string> ids_of(const std::vector<gn::domain::CloneCard>& cards) {
	std::vector<std::string> ids;
	for (const auto& card : cards) ids.push_back(card.id);
	return ids;
}

//判断日: 30 日前 (窓の外) / 16・15 日前 (対象) / 10 日前 (まだ早い)。TS の beforeEach と同じ
struct Fixture : gn::test::PgMigratedSession {
	int id = 0;
	std::int64_t created_at = 0;
	std::int64_t now = 100 * DAY;
	gn::cards::PgCardRepository cards{ session, { [this] { return "card-" + std::to_string(++id); }, [this] { return created_at; } } };
	gn::outcome::PgOutcomeFollowupRepository followups{ session, [this] { return now; } };
	gn::outcome::PgCardOutcomeRepository outcome_repository{ session, [this] { return now; } };
	gn::outcome::CardOutcomeService outcomes{ cards, outcome_repository };

	Fixture() {
		for (const std::int64_t days_ago : { 30, 16, 15, 10 }) {
			created_at = 100 * DAY - days_ago * DAY;
			cards.create(input());
		}
	}

	gn::outcome::FollowupWindow window() const { return gn::outcome::followup_due_window(now, 14, 7); }
};

}

GN_TEST("lists due cards oldest first, skipping cards outside the window, already asked, or with an outcome") {
	Fixture f;
	GN_CHECK(ids_of(f.followups.list_due(f.window(), 10)) == (std::vector<std::string>{ "card-2", "card-3" }));
	GN_CHECK(ids_of(f.followups.list_due(f.window(), 1)) == (std::vector<std::string>{ "card-2" }));

	f.followups.mark_asked("card-2", "101");
	GN_CHECK(ids_of(f.followups.list_due(f.window(), 10)) == (std::vector<std::string>{ "card-3" }));

	f.outcomes.record("card-3", { .adopted_decision = "a", .actual_result = "r", .verdict = "match", .recorded_by = "neco" }, "api");
	GN_CHECK(f.followups.list_due(f.window(), 10).empty());
}

GN_TEST("leaves retired cards out of the due list") {
	Fixture f;
	gn::domain::CardPatch patch;
	patch.retired = true;
	f.cards.update("card-2", patch);
	GN_CHECK(ids_of(f.followups.list_due(f.window(), 10)) == (std::vector<std::string>{ "card-3" }));
}

GN_TEST("rejects a limit that is not a positive integer") {
	Fixture f;
	GN_CHECK_THROWS_WITH(f.followups.list_due(f.window(), 0), std::out_of_range, "follow-up limit must be a positive integer");
}

GN_TEST("finds a follow-up by its message id and marks it answered once") {
	Fixture f;
	GN_CHECK(!f.followups.earliest_outstanding_asked_at().has_value());
	f.followups.mark_asked("card-2", "101");
	f.now += 1'000;
	f.followups.mark_asked("card-3", "102");

	const auto asked = f.followups.find_by_discord_message_id("101");
	GN_CHECK(asked == (gn::outcome::OutcomeFollowup{ "card-2", "101", 100 * DAY, std::nullopt }));
	GN_CHECK(!f.followups.find_by_discord_message_id("999").has_value());
	GN_CHECK(f.followups.earliest_outstanding_asked_at() == std::optional<std::int64_t>(100 * DAY));

	f.now += 1'000;
	f.followups.mark_answered("card-2");
	const std::int64_t answered_at = f.now;
	GN_CHECK(f.followups.find_by_discord_message_id("101")->answered_at == std::optional<std::int64_t>(answered_at));
	GN_CHECK(f.followups.earliest_outstanding_asked_at() == std::optional<std::int64_t>(100 * DAY + 1'000));

	f.now += 1'000;
	f.followups.mark_answered("card-2");
	GN_CHECK(f.followups.find_by_discord_message_id("101")->answered_at == std::optional<std::int64_t>(answered_at));
}

GN_TEST("refuses to ask about the same card twice") {
	Fixture f;
	f.followups.mark_asked("card-2", "101");
	GN_CHECK_THROWS_WITH(f.followups.mark_asked("card-2", "102"), gn::pg::StatementRejected, "SQLSTATE 23505");
}

GN_TEST_MAIN()
