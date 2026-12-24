// Domain: judgment-outcome
//test/outcome/outcome-record.test.ts の CardOutcomeService の移植 (PostgreSQL 版、W4b-1)。ケース名は TS の it('…') と同じ
//  toCardOutcome と summarizeOutcomeStats は outcome_record_test.cpp
#include <string>

#include "cards/card_discarded_error.hpp"
#include "cards/card_not_found_error.hpp"
#include "cards/pg_card_repository.hpp"
#include "check.hpp"
#include "domain/validation_error.hpp"
#include "outcome/card_outcome_service.hpp"
#include "outcome/pg_card_outcome_repository.hpp"
#include "pg/errors.hpp"
#include "pg_migrated_session.hpp"

using gn::domain::CreateCardInput;
using gn::domain::RecordOutcomeInput;

namespace {

int ref_seq = 0;

CreateCardInput input() {
	CreateCardInput in;
	in.domain = "work";
	in.visibility = "public";
	in.situation = "A release is ready but one reviewer is away";
	in.judgment = "Ship behind a feature flag";
	in.rationale = "The flag keeps the change reversible";
	in.confidence = 0.8;
	in.source_ref = "memory:fixture.md#outcome-" + std::to_string(++ref_seq);
	in.source_tier = 1;
	return in;
}

RecordOutcomeInput outcome(const std::string& adopted, const std::string& result, const std::string& verdict) {
	return RecordOutcomeInput{ .adopted_decision = adopted, .actual_result = result, .verdict = verdict, .recorded_by = "neco" };
}

struct Fixture : gn::test::PgMigratedSession {
	int id = 0;
	std::int64_t now = 1'000;
	gn::cards::PgCardRepository cards{ session, { [this] { return "card-" + std::to_string(++id); }, [this] { return ++now; } } };
	gn::outcome::PgCardOutcomeRepository outcomes{ session, [this] { return ++now; } };
	gn::outcome::CardOutcomeService service{ cards, outcomes };
};

}

GN_TEST("enforces the verdict vocabulary in SQL as well") {
	Fixture f;
	f.cards.create(input());
	GN_CHECK_THROWS_WITH(f.session.execute("INSERT INTO card_outcomes VALUES ('card-1', 'a', 'r', 'maybe', 'neco', 'api', 1)"),
		gn::pg::StatementRejected, "SQLSTATE 23514");
}

GN_TEST("records, overwrites and reads outcomes; unknown cards are not found") {
	Fixture f;
	const auto card = f.cards.create(input());
	const auto first = f.service.record(card.id, outcome("Ship behind a feature flag", "No incident", "match"), "cli");
	const auto second = f.service.record(card.id, outcome("Waited for the reviewer", "Shipped a week late", "mismatch"), "ui");

	GN_CHECK_EQ(first.recorded_via, std::string("cli"));
	GN_CHECK(second.recorded_at > first.recorded_at);
	GN_CHECK(f.service.get(card.id) == second);
	GN_CHECK_EQ(f.service.get_many({ card.id, "other" }).size(), std::size_t{ 1 });
	GN_CHECK(f.service.get_many({}).empty());
	GN_CHECK_THROWS_WITH(f.service.get("missing"), gn::cards::CardNotFoundError, "missing");
	GN_CHECK_THROWS_WITH(f.service.record("missing", outcome("a", "r", "match"), "api"), gn::cards::CardNotFoundError, "missing");
}

GN_TEST("filters stats by the decision date and rejects an empty range") {
	Fixture f;
	const auto early = f.cards.create(input());
	const auto late = f.cards.create(input());
	f.service.record(early.id, outcome("a", "r", "match"), "api");
	f.service.record(late.id, outcome("a", "r", "mismatch"), "api");

	const auto before_late = f.service.stats({ .seat = std::nullopt, .from = std::nullopt, .to = late.created_at });
	GN_CHECK_EQ(before_late.total, std::int64_t{ 1 });
	GN_CHECK_EQ(before_late.match, std::int64_t{ 1 });
	const auto from_late = f.service.stats({ .seat = std::nullopt, .from = late.created_at, .to = std::nullopt });
	GN_CHECK_EQ(from_late.total, std::int64_t{ 1 });
	GN_CHECK_EQ(from_late.mismatch, std::int64_t{ 1 });
	GN_CHECK_THROWS_WITH(f.service.stats({ .seat = std::nullopt, .from = 10, .to = 10 }), std::out_of_range, "from must be earlier than to");
}

//--- C++ 版で足したケース ---

GN_TEST("refuses outcomes for discarded cards and leaves them out of the stats") {
	Fixture f;
	const auto kept = f.cards.create(input());
	const auto discarded = f.cards.create(input());
	f.service.record(kept.id, outcome("a", "r", "match"), "api");
	f.service.record(discarded.id, outcome("a", "r", "mismatch"), "api");
	f.session.execute("UPDATE clone_cards SET discarded_at = 5000, discard_reason = 'ended-session' WHERE id = $1", { discarded.id });

	GN_CHECK_THROWS_WITH(f.service.record(discarded.id, outcome("a", "r", "match"), "api"), gn::cards::CardDiscardedError, discarded.id);
	const auto stats = f.service.stats({});
	GN_CHECK_EQ(stats.total, std::int64_t{ 1 });
	GN_CHECK_EQ(stats.match, std::int64_t{ 1 });
}

GN_TEST("groups the stats by confirmed seat with unseated cards last") {
	Fixture f;
	const auto seated = f.cards.create(input());
	const auto unseated = f.cards.create(input());
	f.service.record(seated.id, outcome("a", "r", "match"), "api");
	f.service.record(unseated.id, outcome("a", "r", "mismatch"), "api");
	f.session.execute("INSERT INTO card_seats(card_id, seat, confirmed_by, confirmed_at) VALUES ($1, 'devops', 'neco', 1)", { seated.id });

	const auto stats = f.service.stats({});
	GN_CHECK_EQ(stats.by_seat.size(), std::size_t{ 2 });
	GN_CHECK(stats.by_seat[0].seat == std::optional<std::string>("devops"));
	GN_CHECK_EQ(stats.by_seat[0].match, std::int64_t{ 1 });
	GN_CHECK(!stats.by_seat[1].seat.has_value());
	GN_CHECK_EQ(stats.by_seat[1].mismatch, std::int64_t{ 1 });
	const auto devops = f.service.stats({ .seat = "devops", .from = std::nullopt, .to = std::nullopt });
	GN_CHECK_EQ(devops.total, std::int64_t{ 1 });
}

GN_TEST("refuses a verdict or recording channel outside the vocabulary before writing") {
	Fixture f;
	const auto card = f.cards.create(input());
	GN_CHECK_THROWS_WITH(f.service.record(card.id, outcome("a", "r", "maybe"), "api"), gn::domain::ValidationError, "verdict");
	GN_CHECK_THROWS_WITH(f.service.record(card.id, outcome("a", "r", "match"), "slack"), gn::domain::ValidationError, "recordedVia");
	GN_CHECK(!f.service.get(card.id).has_value());
}

GN_TEST_MAIN()
