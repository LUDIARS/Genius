// Domain: persistence-schema
//id の一覧を 1 つの text[] の引数で渡す (pg::Params::text_array)。IN ($1, …) は 1 文の引数が Portus の上限
//(db_max_params = 64) に掛かり、64 件を超える一覧を引けなかった (W4b-3a で見つけた。質問のキューの 1 ページは 200 件)
#include <map>
#include <string>
#include <vector>

#include "check.hpp"
#include "feedback/pg_card_feedback_repository.hpp"
#include "outcome/pg_card_outcome_repository.hpp"
#include "pg/values.hpp"
#include "pg_migrated_session.hpp"
#include "seats/pg_seat_repository.hpp"

using namespace gn;

namespace {

constexpr int CARD_COUNT = 150;

std::vector<std::string> seed_cards(pg::Session& session) {
	std::vector<std::string> ids;
	for (int i = 0; i < CARD_COUNT; ++i) {
		const std::string id = "C" + std::to_string(i);
		session.execute(
			"INSERT INTO clone_cards(id, domain, visibility, category, situation, judgment, rationale, tags, source_ref, source_tier, confidence,\n"
			"  superseded_by, retired_at, created_at, updated_at)\n"
			"VALUES ($1, 'work', 'public', NULL, 's', 'j', 'r', '[]', $1, 1, 0.5, NULL, NULL, 1, 1)",
			{ id });
		ids.push_back(id);
	}
	return ids;
}

}

GN_TEST("passes quotes, backslashes, commas, braces and non-ASCII through a text array unchanged") {
	test::PgMigratedSession db;
	const std::vector<std::string> values{ "plain", "with \"quote\"", "back\\slash", "a,b", "{brace}", "NULL", "", " spaced ", "日本語" };
	pg::Params params;
	params.text_array(values);
	const auto rows = db.session.query("SELECT value FROM unnest($1::text[]) WITH ORDINALITY AS t(value, n) ORDER BY n", params.views());
	std::vector<std::string> back;
	for (const auto& row : rows) back.push_back(pg::required_text(row, 0, "value"));
	GN_CHECK(back == values);
	pg::Params empty;
	empty.text_array({});
	GN_CHECK(db.session.query("SELECT unnest($1::text[])", empty.views()).empty());
}

GN_TEST("reads seats, feedback summaries and outcomes for more ids than one statement has parameters") {
	test::PgMigratedSession db;
	const auto ids = seed_cards(db.session);
	for (const auto& id : ids) {
		db.session.execute("INSERT INTO card_seats(card_id, seat, confirmed_by, confirmed_at) VALUES ($1, 'quality', 'neco', 1)", { id });
		db.session.execute("INSERT INTO card_feedback(id, card_id, rating, query_id, source, note, created_at) VALUES ('F' || $1, $1, 'good', NULL, NULL, NULL, 1)", { id });
		db.session.execute(
			"INSERT INTO card_outcomes(card_id, adopted_decision, actual_result, verdict, recorded_by, recorded_via, recorded_at)\n"
			"VALUES ($1, 'd', 'r', 'match', 'neco', 'api', 1)",
			{ id });
	}
	GN_CHECK_EQ(seats::PgSeatRepository(db.session).seats_of(ids).size(), std::size_t{ CARD_COUNT });
	GN_CHECK_EQ(feedback::PgCardFeedbackRepository(db.session).summaries(ids).size(), std::size_t{ CARD_COUNT });
	GN_CHECK_EQ(outcome::PgCardOutcomeRepository(db.session).get_many(ids).size(), std::size_t{ CARD_COUNT });
}

GN_TEST_MAIN()
