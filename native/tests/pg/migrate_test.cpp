// Domain: persistence-schema
//PostgreSQL 版のマイグレーション (gn::pg::run_pg_migrations) と v13 の基準スキーマを本物の PostgreSQL で確かめる
#include <array>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "check.hpp"
#include "pg/errors.hpp"
#include "pg/migrate.hpp"
#include "pg_test_database.hpp"

namespace {

template <class Body>
gn::pg::StatementRejected rejection_of(Body&& body) {
	try {
		body();
	} catch (const gn::pg::StatementRejected& error) {
		return error;
	}
	throw gn::test::Failure("expected StatementRejected");
}

std::string vector_text(float head) {
	std::string text = "[" + std::to_string(head);
	for (int i = 1; i < 1024; ++i) text += ",0";
	return text + "]";
}

const char* INSERT_CARD = "INSERT INTO clone_cards (id, domain, visibility, situation, judgment, rationale, tags, source_ref, source_tier, confidence, created_at, updated_at, category) "
						  "VALUES ($1, 'work', 'public', 's', 'j', 'r', $2, $3, 1, 0.5, 1, 1, $4)";

}

GN_TEST("applies the v13 baseline and v14 to v19 once and records them") {
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	GN_CHECK(gn::pg::run_pg_migrations(*pool, gn::pg::all_pg_migrations(), [] { return std::int64_t{ 1234 }; }) == (std::vector<int>{ 13, 14, 15, 16, 17, 18, 19 }));
	GN_CHECK(gn::pg::run_pg_migrations(*pool).empty());
	gn::pg::Session session(*pool);
	const auto rows = session.query("SELECT version, name, applied_at FROM schema_migrations ORDER BY version");
	GN_CHECK_EQ(rows.size(), std::size_t{ 7 });
	GN_CHECK_EQ(*rows[0][0], std::string("13"));
	GN_CHECK_EQ(*rows[0][1], std::string("baseline_from_sqlite_v13"));
	GN_CHECK_EQ(*rows[0][2], std::string("1234"));
	GN_CHECK_EQ(*rows[1][0], std::string("14"));
	GN_CHECK_EQ(*rows[2][0], std::string("15"));
	GN_CHECK_EQ(*rows[2][1], std::string("card_feedback_insert_order"));
	GN_CHECK_EQ(*rows[3][1], std::string("question_targets_insert_order"));
	GN_CHECK_EQ(*rows[4][1], std::string("ingest_failures_fractional_mtime"));
	GN_CHECK_EQ(*rows[5][1], std::string("card_outcome_proposals"));
	GN_CHECK_EQ(*rows[6][1], std::string("service_chains"));
}

GN_TEST("creates the same tables as SQLite v13 (vec0 shadow tables aside) plus the v14 write versions, the v18 outcome proposals and the v19 service chains") {
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	(void)gn::pg::run_pg_migrations(*pool);
	gn::pg::Session session(*pool);
	const auto rows = session.query("SELECT table_name FROM information_schema.tables WHERE table_schema = $1 ORDER BY table_name",
		{ std::string_view(schema.name()) });
	std::vector<std::string> names;
	for (const auto& row : rows) names.push_back(*row[0]);
	const std::vector<std::string> expected{ "card_categories", "card_feedback", "card_outcome_followups", "card_outcome_proposal_attempts",
		"card_outcome_proposals", "card_outcomes",
		"card_seat_proposals", "card_seats", "clone_card_revisions", "clone_cards", "clone_vec", "distill_runs", "elegantia_outbox",
		"embedding_cache", "embedding_meta", "genius_write_versions", "ingest_failures", "ingest_state", "query_log", "question_answers", "question_targets",
		"questions", "schema_migrations", "service_chains" };
	GN_CHECK(names == expected);
}

GN_TEST("rejects versions that are not strictly ascending without touching the database") {
	static constexpr std::array<std::string_view, 1> statements{ "CREATE TABLE should_not_exist (n INTEGER)" };
	const std::array<gn::pg::PgMigration, 2> migrations{ gn::pg::PgMigration{ 2, "b", statements }, gn::pg::PgMigration{ 2, "c", statements } };
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	GN_CHECK_THROWS_WITH(gn::pg::run_pg_migrations(*pool, migrations), std::invalid_argument, "ascending");
	gn::pg::Session session(*pool);
	GN_CHECK(session.query("SELECT to_regclass('should_not_exist')").at(0).at(0) == std::nullopt);
}

GN_TEST("a failing migration rolls back alone and keeps the earlier ones") {
	static constexpr std::array<std::string_view, 1> good{ "CREATE TABLE first_table (n INTEGER)" };
	static constexpr std::array<std::string_view, 2> bad{ "CREATE TABLE second_table (n INTEGER)", "SELECT * FROM missing_table" };
	const std::array<gn::pg::PgMigration, 2> migrations{ gn::pg::PgMigration{ 1, "good", good }, gn::pg::PgMigration{ 2, "bad", bad } };
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	GN_CHECK_EQ(rejection_of([&] { (void)gn::pg::run_pg_migrations(*pool, migrations); }).sqlstate(), std::string("42P01"));
	gn::pg::Session session(*pool);
	GN_CHECK(session.query("SELECT to_regclass('first_table')").at(0).at(0).has_value());
	GN_CHECK(!session.query("SELECT to_regclass('second_table')").at(0).at(0).has_value());
	GN_CHECK_EQ(session.query("SELECT string_agg(version::text, ',') FROM schema_migrations").at(0).at(0).value(), std::string("1"));
}

GN_TEST("concurrent runs apply each migration exactly once") {
	gn::test::TestSchema schema;
	auto pool = schema.pool({ .capacity = 4 });
	std::atomic<int> total{ 0 };
	std::atomic<int> failures{ 0 };
	std::vector<std::thread> threads;
	for (int i = 0; i < 3; ++i) {
		threads.emplace_back([&] {
			try {
				total += static_cast<int>(gn::pg::run_pg_migrations(*pool).size());
			} catch (...) {
				++failures;
			}
		});
	}
	for (auto& thread : threads) thread.join();
	GN_CHECK_EQ(failures.load(), 0);
	GN_CHECK_EQ(total.load(), static_cast<int>(gn::pg::all_pg_migrations().size()));
}

GN_TEST("an unknown category is a foreign key violation with the constraint name") {
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	(void)gn::pg::run_pg_migrations(*pool);
	gn::pg::Session session(*pool);
	const auto error = rejection_of([&] { session.execute(INSERT_CARD, { "c1", "[]", "ref-1", "no-such-category" }); });
	GN_CHECK_EQ(error.sqlstate(), std::string("23503"));
	GN_CHECK_EQ(error.constraint(), std::string("clone_cards_category_fkey"));
	session.execute("INSERT INTO card_categories (name, description, created_at) VALUES ('design', 'd', 1)");
	session.execute(INSERT_CARD, { "c1", "[\"a\"]", "ref-1", "design" });
	session.execute(INSERT_CARD, { "c2", "[]", "ref-2", std::nullopt });
}

GN_TEST("v14 seeds the category vocabulary and counts every clone_cards row change but not empty updates") {
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	(void)gn::pg::run_pg_migrations(*pool);
	gn::pg::Session session(*pool);
	GN_CHECK_EQ(*session.query("SELECT string_agg(name, ',' ORDER BY name COLLATE \"C\") FROM card_categories").at(0).at(0),
		std::string("data-privacy,delegation,general,impl-design,issue-discovery,ops-lifecycle,review,workflow,writing"));
	const auto version = [&] { return *session.query("SELECT version FROM genius_write_versions WHERE name = 'clone_cards'").at(0).at(0); };
	GN_CHECK_EQ(version(), std::string("0"));
	session.execute(INSERT_CARD, { "c1", "[]", "ref-1", std::nullopt });
	session.execute(INSERT_CARD, { "c2", "[]", "ref-2", std::nullopt });
	GN_CHECK_EQ(version(), std::string("2"));
	session.execute("UPDATE clone_cards SET confidence = 0.6 WHERE id = 'missing'");
	GN_CHECK_EQ(version(), std::string("2"));
	session.execute("UPDATE clone_cards SET confidence = 0.6");
	GN_CHECK_EQ(version(), std::string("4"));
	session.execute("TRUNCATE clone_cards CASCADE");
	GN_CHECK_EQ(version(), std::string("5"));
	//呼び出し側の search_path が違っても、作ったスキーマの表を進める
	session.execute("SET search_path TO public");
	session.execute("INSERT INTO " + schema.name() + ".clone_cards (id, domain, visibility, situation, judgment, rationale, tags, source_ref, source_tier, confidence, created_at, updated_at) "
		"VALUES ('c3', 'work', 'public', 's', 'j', 'r', '[]', 'ref-3', 1, 0.5, 1, 1)");
	GN_CHECK_EQ(*session.query("SELECT version FROM " + schema.name() + ".genius_write_versions WHERE name = 'clone_cards'").at(0).at(0), std::string("6"));
}

GN_TEST("tags must be a JSON array") {
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	(void)gn::pg::run_pg_migrations(*pool);
	gn::pg::Session session(*pool);
	for (const std::string_view tags : { "{}", "\"a\"", "not json" }) {
		GN_CHECK_EQ(rejection_of([&] { session.execute(INSERT_CARD, { "c1", tags, "ref-1", std::nullopt }); }).sqlstate(), std::string("23514"));
	}
}

GN_TEST("blank text and whitespace-only text are rejected like SQLite's length(trim(x)) > 0") {
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	(void)gn::pg::run_pg_migrations(*pool);
	gn::pg::Session session(*pool);
	GN_CHECK_EQ(rejection_of([&] {
		session.execute("INSERT INTO card_categories (name, description, created_at) VALUES ('   ', 'd', 1)");
	}).sqlstate(), std::string("23514"));
}

GN_TEST("clone_vec holds 1024-dimension vectors and orders neighbours by exact L2 distance") {
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	(void)gn::pg::run_pg_migrations(*pool);
	gn::pg::Session session(*pool);
	for (const auto& [id, head] : std::array<std::pair<const char*, float>, 3>{ { { "far", 9.0F }, { "near", 1.0F }, { "mid", 4.0F } } }) {
		session.execute("INSERT INTO clone_vec (card_id, embedding) VALUES ($1, $2::vector)", { id, vector_text(head) });
	}
	const auto rows = session.query("SELECT card_id, embedding <-> $1::vector AS distance FROM clone_vec ORDER BY distance LIMIT 2", { vector_text(0.0F) });
	GN_CHECK_EQ(rows.size(), std::size_t{ 2 });
	GN_CHECK_EQ(*rows[0][0], std::string("near"));
	GN_CHECK_EQ(*rows[0][1], std::string("1"));
	GN_CHECK_EQ(*rows[1][0], std::string("mid"));
	GN_CHECK_EQ(rejection_of([&] { session.execute("INSERT INTO clone_vec (card_id, embedding) VALUES ('short', '[1,2,3]')"); }).sqlstate(), std::string("22000"));
}

GN_TEST("seat proposal status and decision columns stay consistent") {
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	(void)gn::pg::run_pg_migrations(*pool);
	gn::pg::Session session(*pool);
	session.execute(INSERT_CARD, { "c1", "[]", "ref-1", std::nullopt });
	GN_CHECK_EQ(rejection_of([&] {
		session.execute("INSERT INTO card_seat_proposals (card_id, proposed_seat, confidence, status, created_at) VALUES ('c1', 'pm', 0.5, 'confirmed', 1)");
	}).sqlstate(), std::string("23514"));
	GN_CHECK_EQ(rejection_of([&] {
		session.execute("INSERT INTO card_seats (card_id, seat, confirmed_by, confirmed_at) VALUES ('c1', 'ceo', 'me', 1)");
	}).sqlstate(), std::string("23514"));
}

GN_TEST("deleting a card cascades to its feedback and outcome") {
	gn::test::TestSchema schema;
	auto pool = schema.pool();
	(void)gn::pg::run_pg_migrations(*pool);
	gn::pg::Session session(*pool);
	session.execute(INSERT_CARD, { "c1", "[]", "ref-1", std::nullopt });
	session.execute("INSERT INTO card_feedback (id, card_id, rating, created_at) VALUES ('f1', 'c1', 'good', 1)");
	session.execute("INSERT INTO card_outcomes (card_id, adopted_decision, actual_result, verdict, recorded_by, recorded_via, recorded_at) "
					"VALUES ('c1', 'a', 'b', 'match', 'me', 'cli', 1)");
	session.execute("DELETE FROM clone_cards WHERE id = 'c1'");
	GN_CHECK_EQ(session.query("SELECT (SELECT count(*) FROM card_feedback) + (SELECT count(*) FROM card_outcomes)").at(0).at(0).value(), std::string("0"));
}

GN_TEST_MAIN()
