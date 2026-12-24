// Domain: cards-store
//test/services/card-discard.test.ts の移植 (PostgreSQL 版、W4b-4)。ケース名は TS の it('…') と同じ
#include <string>
#include <vector>

#include "cards/card_discarded_error.hpp"
#include "cards/pg_card_revision_repository.hpp"
#include "check.hpp"
#include "elegantia/quality_route_eligibility.hpp"
#include "eval/recall.hpp"
#include "feedback/card_feedback_service.hpp"
#include "outcome/card_outcome_service.hpp"
#include "pg/errors.hpp"
#include "query/query_service.hpp"
#include "questions/pg_gap_repository.hpp"
#include "services/card_service_fixture.hpp"

using namespace gn;
using test::CardServiceFixture;

namespace {

domain::CreateCardInput card_input(std::optional<std::string> discard_reason = std::nullopt,
	const std::string& source_ref = "claude-jsonl:proj/session.jsonl#card-sha256-1") {
	domain::CreateCardInput in;
	in.domain = "work";
	in.visibility = "public";
	in.situation = "A session ended while asking which option to take";
	in.judgment = "Option A";
	in.rationale = "Proposed by the assistant, never confirmed by the human";
	in.tags = { "fixture" };
	in.confidence = 0.4;
	in.source_ref = source_ref;
	in.source_tier = 2;
	in.discard_reason = std::move(discard_reason);
	return in;
}

const std::string ENDED = "ended-session";

}

GN_TEST("stores the discard timestamp and reason together at creation") {
	CardServiceFixture f;
	const auto card = f.service.save_checked_with_embedding(card_input(ENDED));
	GN_CHECK(card.discarded_at.has_value());
	GN_CHECK(card.discard_reason == ENDED);
	const auto stored = f.cards.require_by_id(card.id);
	GN_CHECK(stored.discarded_at == card.discarded_at);
	GN_CHECK(stored.discard_reason == ENDED);

	const auto active = f.service.save_checked_with_embedding(card_input(std::nullopt, "memory:a.md#1"));
	GN_CHECK(!active.discarded_at);
	GN_CHECK(!active.discard_reason);
}

GN_TEST("never appears in list, count, vector search, query port, or public export") {
	CardServiceFixture f;
	(void)f.service.save_checked_with_embedding(card_input(ENDED));

	GN_CHECK(f.cards.list().empty());
	GN_CHECK_EQ(f.cards.count(), std::int64_t{ 0 });
	GN_CHECK(f.vectors.search(test::unit_vector(), 5).empty());
	GN_CHECK(f.query_port.search(test::unit_vector(), test::limit_of(5)).empty());
	GN_CHECK(f.stats.export_public().empty());
}

GN_TEST("is listed only when includeDiscarded is requested") {
	CardServiceFixture f;
	const auto active = f.service.save_checked_with_embedding(card_input(std::nullopt, "memory:a.md#1"));
	const auto discarded = f.service.save_checked_with_embedding(card_input(ENDED));

	const std::vector<std::string> only_active{ active.id };
	GN_CHECK(test::ids_of(f.cards.list()) == only_active);
	cards::CardListFilters filters;
	filters.include_discarded = true;
	const std::vector<std::string> both{ active.id, discarded.id };
	GN_CHECK(test::sorted(test::ids_of(f.cards.list(filters))) == test::sorted(both));
	cards::CardCountOptions options;
	options.include_discarded = true;
	GN_CHECK_EQ(f.cards.count(options), std::int64_t{ 2 });
	const auto snapshot = f.stats.get();
	GN_CHECK_EQ(snapshot.total, std::int64_t{ 2 });
	GN_CHECK_EQ(snapshot.active, std::int64_t{ 1 });
	GN_CHECK_EQ(snapshot.discarded, std::int64_t{ 1 });
}

GN_TEST("is never matched as a distillation duplicate") {
	CardServiceFixture f;
	const auto stored = f.service.save_checked_with_embedding(card_input(ENDED));
	GN_CHECK(!f.gateway.find_duplicate(stored, 0.9));
}

GN_TEST("does not count as a hit in recall evaluation") {
	CardServiceFixture f;
	const auto stored = f.service.save_checked_with_embedding(card_input(ENDED));
	query::QueryService queries({ .embedder = f.embedder, .vectors = f.query_port });
	const std::vector<eval::GoldRecord> records{ { "which option", { stored.source_ref } } };
	const auto evaluation = eval::evaluate_recall_at_k(records, [&](std::span<const query::QueryInput> inputs) {
		std::vector<std::vector<std::string>> refs;
		for (const auto& result : queries.query_many(inputs)) {
			auto& found = refs.emplace_back();
			for (const auto& card : result.cards) found.push_back(card.source_ref);
		}
		return refs;
	}, 5);
	GN_CHECK_EQ(evaluation.hits, std::int64_t{ 0 });
}

GN_TEST("stays discarded through a patch, which cannot clear it") {
	CardServiceFixture f;
	const auto stored = f.service.save_checked_with_embedding(card_input(ENDED));
	auto patch = test::retired_patch(false);
	patch.judgment = "Option B";
	(void)f.service.patch(stored.id, patch, "ui");
	GN_CHECK(f.cards.require_by_id(stored.id).discarded_at == stored.discarded_at);
	GN_CHECK(f.cards.list().empty());
}

GN_TEST("is not eligible for Elegantia and is not curation material") {
	CardServiceFixture f;
	const auto stored = f.service.save_checked_with_embedding(card_input(ENDED));
	GN_CHECK(!elegantia::quality_route_eligible(stored));
	//discard が無ければ、退役して改訂のあるカードは整理の gap に挙がる
	(void)f.service.patch(stored.id, test::retired_patch(true), "ui");
	questions::PgGapRepository gaps(f.session);
	GN_CHECK(gaps.list_curation(10).empty());
	GN_CHECK(gaps.list_low_confidence(0.9, 10).empty());
}

GN_TEST("refuses feedback and outcomes so they never feed learning") {
	CardServiceFixture f;
	const auto stored = f.service.save_checked_with_embedding(card_input(ENDED));
	feedback::PgCardFeedbackRepository feedback_rows(f.session);
	cards::PgCardRevisionRepository revisions(f.session);
	feedback::CardFeedbackService feedback_service(f.session, f.cards, feedback_rows, revisions);
	domain::RecordCardFeedbackInput good;
	good.rating = "good";
	GN_CHECK_THROWS_WITH(feedback_service.record(stored.id, good), cards::CardDiscardedError, stored.id);

	outcome::PgCardOutcomeRepository outcome_rows(f.session);
	outcome::CardOutcomeService outcomes(f.cards, outcome_rows);
	domain::RecordOutcomeInput input;
	input.adopted_decision = "a";
	input.actual_result = "r";
	input.verdict = "match";
	input.recorded_by = "neco";
	GN_CHECK_THROWS_WITH(outcomes.record(stored.id, input, "api"), cards::CardDiscardedError, stored.id);
}

GN_TEST("rejects a discard timestamp without a reason at the schema level") {
	test::PgMigratedSession db;
	GN_CHECK_THROWS_WITH(db.session.execute(
		"INSERT INTO clone_cards(\n"
		"  id, domain, visibility, category, situation, judgment, rationale, tags,\n"
		"  source_ref, source_tier, confidence, discarded_at, created_at, updated_at\n"
		") VALUES ('x', 'work', 'public', NULL, 's', 'j', 'r', '[]', 'memory:x#1', 1, 0.5, 5, 1, 1)"),
		pg::StatementRejected, "23514");
}

GN_TEST_MAIN()
