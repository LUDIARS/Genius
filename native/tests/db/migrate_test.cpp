// Domain: persistence-schema
//移植元: test/db-migrations.test.ts (describe "database migrations")。ケース名は TS の it('…') と同じ
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../check.hpp"
#include "../temp_dir.hpp"
#include "db/database.hpp"
#include "db/migrate.hpp"

namespace {

using lapilli::sqlite::BlobView;
using lapilli::sqlite::Database;
using lapilli::sqlite::Statement;

Database migrated_memory_database() {
	auto database = gn::db::open_database(":memory:");
	gn::db::run_migrations(database);
	return database;
}

std::vector<gn::db::Migration> migrations_through(int version) {
	std::vector<gn::db::Migration> selected;
	for (const auto& migration : gn::db::all_migrations()) {
		if (migration.version <= version) selected.push_back(migration);
	}
	return selected;
}

std::vector<std::string> column_texts(Database& db, const std::string& sql, int column = 0) {
	std::vector<std::string> values;
	db.prepare(sql).for_each([&](const Statement& row) { values.push_back(row.column_text(column)); });
	return values;
}

//expect.arrayContaining と同じ: expected の要素がすべて actual にある
bool contains_all(const std::vector<std::string>& actual, const std::vector<std::string>& expected) {
	return std::all_of(expected.begin(), expected.end(), [&](const std::string& name) {
		return std::find(actual.begin(), actual.end(), name) != actual.end();
	});
}

bool contains(const std::vector<std::string>& values, const std::string& value) {
	return std::find(values.begin(), values.end(), value) != values.end();
}

//PRAGMA index_list の 1 行 (名前・unique・partial)
struct IndexInfo {
	std::string name;
	std::int64_t unique = 0;
	std::int64_t partial = 0;
};

std::optional<IndexInfo> find_index(Database& db, const std::string& table, const std::string& name) {
	std::optional<IndexInfo> found;
	db.prepare("PRAGMA index_list('" + table + "')").for_each([&](const Statement& row) {
		//列は seq, name, unique, origin, partial
		if (row.column_text(1) == name) found = IndexInfo{ .name = row.column_text(1), .unique = row.column_int64(2), .partial = row.column_int64(4) };
	});
	return found;
}

std::vector<std::uint8_t> vector2(float first, float second) {
	std::vector<float> values(1024, 0.0f);
	values[0] = first;
	values[1] = second;
	std::vector<std::uint8_t> bytes(values.size() * sizeof(float));
	for (std::size_t i = 0; i < values.size(); ++i) {
		const auto raw = std::bit_cast<std::array<std::uint8_t, sizeof(float)>>(values[i]);
		for (std::size_t b = 0; b < sizeof(float); ++b) bytes[i * sizeof(float) + b] = raw[b];
	}
	return bytes;
}

bool throws(auto&& fn) {
	try {
		fn();
	} catch (const std::exception&) {
		return true;
	}
	return false;
}

std::string error_message(auto&& fn) {
	try {
		fn();
	} catch (const std::exception& e) {
		return e.what();
	}
	return "";
}

}

GN_TEST("creates every specified table and migration/cache support idempotently") {
	auto database = migrated_memory_database();
	GN_CHECK(gn::db::run_migrations(database).empty());

	const auto names = column_texts(database, "SELECT name FROM sqlite_master WHERE type IN ('table', 'view') ORDER BY name");
	GN_CHECK(contains_all(names, {
		"clone_cards", "clone_vec", "card_categories", "clone_card_revisions", "embedding_cache", "embedding_meta",
		"ingest_state", "distill_runs", "schema_migrations", "query_log", "questions", "question_targets",
		"question_answers", "card_feedback",
	}));
	const auto indexes = column_texts(database, "SELECT name FROM sqlite_master WHERE type = 'index' ORDER BY name");
	GN_CHECK(contains_all(indexes, {
		"idx_clone_cards_domain_visibility", "idx_clone_cards_source_ref", "idx_clone_cards_superseded_by",
		"idx_clone_cards_category", "idx_clone_cards_retired_at", "idx_clone_cards_decided_by",
		"idx_clone_card_revisions_card_id", "idx_query_log_created_at", "idx_questions_status",
		"idx_question_targets_question_id", "idx_question_targets_dedupe", "idx_question_answers_question_id",
		"idx_embedding_meta_one_active", "idx_card_feedback_card",
	}));
	const auto card_columns = database.table_columns("clone_cards");
	for (const auto* column : { "category", "retired_at", "retired_reason", "feedback_reset_at", "decided_by" }) {
		GN_CHECK(contains(card_columns, column));
	}
	GN_CHECK(contains(database.table_columns("question_answers"), "answered_by"));
	GN_CHECK(contains(database.table_columns("embedding_cache"), "format_version"));
	const auto source_ref_index = find_index(database, "clone_cards", "idx_clone_cards_source_ref");
	GN_CHECK(source_ref_index.has_value());
	GN_CHECK_EQ(source_ref_index->unique, std::int64_t{ 1 });
}

GN_TEST("seeds the controlled category vocabulary exactly once") {
	auto database = migrated_memory_database();
	GN_CHECK(gn::db::run_migrations(database).empty());

	const auto names = column_texts(database, "SELECT name FROM card_categories ORDER BY name");
	const std::vector<std::string> expected = {
		"data-privacy", "delegation", "general", "impl-design", "issue-discovery", "ops-lifecycle", "review", "workflow", "writing",
	};
	GN_CHECK(names == expected);
}

GN_TEST("adds issue-discovery when upgrading an existing version 8 database") {
	auto database = gn::db::open_database(":memory:");
	const auto through8 = migrations_through(8);
	GN_CHECK((gn::db::run_migrations(database, through8) == std::vector<int>{ 1, 2, 3, 4, 5, 6, 7, 8 }));
	auto count = database.prepare("SELECT count(*) AS count FROM card_categories WHERE name = ?");
	const auto count_of = [&](const std::string& name) {
		count.bind(1, name);
		return count.first([](const Statement& row) { return row.column_int64(0); }).value();
	};
	GN_CHECK_EQ(count_of("issue-discovery"), std::int64_t{ 0 });

	GN_CHECK((gn::db::run_migrations(database) == std::vector<int>{ 9, 10, 11, 12, 13 }));
	auto row = database.prepare("SELECT name, description FROM card_categories WHERE name = ?");
	row.bind(1, std::string("issue-discovery"));
	const auto category = row.first([](const Statement& r) { return std::pair{ r.column_text(0), r.column_text(1) }; });
	GN_CHECK(category.has_value());
	GN_CHECK_EQ(category->first, std::string("issue-discovery"));
	GN_CHECK_EQ(category->second, std::string("課題発見判断 — 問題の上流原因の指摘・将来リスクの提起・課題の起案"));

	GN_CHECK(gn::db::run_migrations(database).empty());
	GN_CHECK_EQ(count_of("issue-discovery"), std::int64_t{ 1 });
}

GN_TEST("adds nullable, bounded decision authors without attributing existing rows") {
	auto database = gn::db::open_database(":memory:");
	GN_CHECK((gn::db::run_migrations(database, migrations_through(9)) == std::vector<int>{ 1, 2, 3, 4, 5, 6, 7, 8, 9 }));
	database.exec(R"SQL(
      INSERT INTO clone_cards(
        id, domain, visibility, category, situation, judgment, rationale, tags,
        source_ref, source_tier, confidence, superseded_by, retired_at, created_at, updated_at
      ) VALUES ('CARD1', 'work', 'sensitive', 'review', 's', 'j', 'r', '[]',
        'fixture:card', 1, 1, NULL, NULL, 1, 1);
      INSERT INTO questions(
        id, question, context, category, domain, visibility, gap_kind, status, created_at
      ) VALUES ('Q1', 'q', 'c', 'review', 'work', 'sensitive', 'low-confidence', 'open', 1);
      INSERT INTO question_answers(id, question_id, text, answered_via, card_id, created_at)
      VALUES ('A1', 'Q1', 'a', 'discord', NULL, 1);
    )SQL");

	GN_CHECK((gn::db::run_migrations(database) == std::vector<int>{ 10, 11, 12, 13 }));
	auto decided = database.prepare("SELECT decided_by FROM clone_cards WHERE id = 'CARD1'");
	GN_CHECK(decided.first([](const Statement& r) { return r.column_is_null(0); }).value());
	auto answered = database.prepare("SELECT answered_by FROM question_answers WHERE id = 'A1'");
	GN_CHECK(answered.first([](const Statement& r) { return r.column_is_null(0); }).value());
	GN_CHECK(throws([&] {
		database.prepare("UPDATE clone_cards SET decided_by = ? WHERE id = 'CARD1'").bind_all(std::string(65, 'x')).run();
	}));
	GN_CHECK(throws([&] { database.prepare("UPDATE question_answers SET answered_by = '' WHERE id = 'A1'").run(); }));
}

GN_TEST("rejects clone_cards writes whose category is outside card_categories") {
	auto database = migrated_memory_database();
	auto insert = database.prepare(R"SQL(INSERT INTO clone_cards(
         id, domain, visibility, category, situation, judgment, rationale, tags,
         source_ref, source_tier, confidence, superseded_by, created_at, updated_at
       ) VALUES (?, 'work', 'sensitive', ?, 's', 'j', 'r', '[]', ?, 1, 0.5, NULL, 1, 1))SQL");
	const std::string rejected = "category must exist in card_categories";

	GN_CHECK(error_message([&] {
		insert.bind_all(std::string("01CARD1"), std::string("not-a-category"), std::string("fixture:one")).run();
	}).find(rejected) != std::string::npos);
	GN_CHECK(!throws([&] { insert.bind_all(std::string("01CARD2"), std::string("impl-design"), std::string("fixture:two")).run(); }));
	GN_CHECK(!throws([&] { insert.bind_all(std::string("01CARD3"), nullptr, std::string("fixture:three")).run(); }));
	GN_CHECK(error_message([&] {
		database.prepare("UPDATE clone_cards SET category = ? WHERE id = ?")
			.bind_all(std::string("still-not-a-category"), std::string("01CARD2"))
			.run();
	}).find(rejected) != std::string::npos);
}

GN_TEST("adds retired_at as a partial-indexed nullable column that leaves rows active") {
	auto database = migrated_memory_database();
	database.prepare(R"SQL(INSERT INTO clone_cards(
           id, domain, visibility, category, situation, judgment, rationale, tags,
           source_ref, source_tier, confidence, superseded_by, created_at, updated_at
         ) VALUES (?, 'work', 'public', NULL, 's', 'j', 'r', '[]', ?, 1, 0.5, NULL, 1, 1))SQL")
		.bind_all(std::string("01RETIRE1"), std::string("fixture:retire"))
		.run();

	//列を書かずに入れた行は活性: 0 ではなく NULL
	std::vector<bool> nulls;
	database.prepare("SELECT retired_at FROM clone_cards").for_each([&](const Statement& r) { nulls.push_back(r.column_is_null(0)); });
	GN_CHECK((nulls == std::vector<bool>{ true }));
	const auto retired_index = find_index(database, "clone_cards", "idx_clone_cards_retired_at");
	GN_CHECK(retired_index.has_value());
	GN_CHECK_EQ(retired_index->partial, std::int64_t{ 1 });
}

GN_TEST("uses WAL for a file-backed database") {
	gn::test::TempDir dir;
	auto database = gn::db::open_database(dir.file("genius.db"));
	auto mode = database.prepare("PRAGMA journal_mode");
	GN_CHECK_EQ(mode.first([](const Statement& r) { return r.column_text(0); }).value(), std::string("wal"));
}

GN_TEST("runs a real sqlite-vec KNN query over fixed vectors") {
	auto database = migrated_memory_database();
	auto insert = database.prepare("INSERT INTO clone_vec(card_id, embedding) VALUES (?, ?)");
	const auto near = vector2(1, 0);
	const auto far = vector2(0, 1);
	insert.bind_all(std::string("near"), BlobView(near)).run();
	insert.bind_all(std::string("far"), BlobView(far)).run();

	const auto query = vector2(0.9f, 0.1f);
	auto knn = database.prepare("SELECT card_id, distance FROM clone_vec WHERE embedding MATCH ? AND k = ? ORDER BY distance");
	knn.bind(1, BlobView(query)).bind(2, 2);
	std::vector<std::string> ids;
	knn.for_each([&](const Statement& r) { ids.push_back(r.column_text(0)); });
	GN_CHECK((ids == std::vector<std::string>{ "near", "far" }));
}

GN_TEST("deduplicates question subjects while allowing cards to appear in several pairs") {
	auto database = migrated_memory_database();
	auto insert_question = database.prepare(R"SQL(INSERT INTO questions(
         id, question, context, category, domain, visibility, gap_kind, status, created_at
       ) VALUES (?, 'q', 'c', 'general', 'work', 'sensitive', 'contradiction', 'open', 1))SQL");
	insert_question.bind_all(std::string("Q1")).run();
	insert_question.bind_all(std::string("Q2")).run();
	auto insert_target = database.prepare("INSERT INTO question_targets(id, question_id, target_kind, target_id) VALUES (?, ?, ?, ?)");
	const auto target = [&](const char* id, const char* question, const char* kind, const char* subject) {
		return throws([&] {
			insert_target.bind_all(std::string(id), std::string(question), std::string(kind), std::string(subject)).run();
		});
	};

	GN_CHECK(!target("T1", "Q1", "card-context", "CARD1"));
	GN_CHECK(!target("T2", "Q2", "card-context", "CARD1"));
	GN_CHECK(!target("T3", "Q1", "card-pair", "CARD1:CARD2"));
	GN_CHECK(target("T4", "Q2", "card-pair", "CARD1:CARD2"));
	GN_CHECK(!target("T5", "Q1", "category", "review"));
	GN_CHECK(target("T6", "Q2", "category", "review"));
}

//--- C++ 版で足したケース (移植元に無い) -------------------------------------------------------------

GN_TEST("rejects a migration list whose versions do not strictly increase") {
	auto database = gn::db::open_database(":memory:");
	auto list = migrations_through(3);
	std::swap(list[1], list[2]);
	GN_CHECK_THROWS(gn::db::run_migrations(database, list));
	//何も当てていない (schema_migrations も作らない)
	GN_CHECK(database.table_columns("schema_migrations").empty());
}

GN_TEST("rolls back a failing migration and keeps the earlier ones") {
	auto database = gn::db::open_database(":memory:");
	auto list = migrations_through(2);
	list.push_back({ 3, "fails halfway", false, [](lapilli::sqlite::Database& db) {
		db.exec("CREATE TABLE half_done (x INTEGER)");
		db.exec("THIS IS NOT SQL");
	} });
	GN_CHECK_THROWS(gn::db::run_migrations(database, list));
	GN_CHECK(database.table_columns("half_done").empty());
	GN_CHECK((column_texts(database, "SELECT version FROM schema_migrations ORDER BY version") == std::vector<std::string>{ "1", "2" }));
}

GN_TEST("restores foreign_keys after rebuilding a referenced table, also on failure") {
	auto database = gn::db::open_database(":memory:");
	auto list = migrations_through(12);
	gn::db::run_migrations(database, list);
	list.push_back({ 13, "broken rebuild", true, [](lapilli::sqlite::Database&) { throw std::runtime_error("boom"); } });
	GN_CHECK_THROWS(gn::db::run_migrations(database, list));
	auto fk = database.prepare("PRAGMA foreign_keys");
	GN_CHECK_EQ(fk.first([](const Statement& r) { return r.column_int64(0); }).value(), std::int64_t{ 1 });
	//本物の 13 はその後に当てられる
	GN_CHECK((gn::db::run_migrations(database) == std::vector<int>{ 13 }));
	GN_CHECK_EQ(fk.first([](const Statement& r) { return r.column_int64(0); }).value(), std::int64_t{ 1 });
}

GN_TEST("migration 13 keeps every question row and its children when rebuilding questions") {
	auto database = gn::db::open_database(":memory:");
	gn::db::run_migrations(database, migrations_through(12));
	database.exec(R"SQL(
      INSERT INTO questions(id, question, context, category, domain, visibility, gap_kind, status, created_at)
        VALUES ('Q1', 'q1', 'c', 'review', 'work', 'sensitive', 'low-confidence', 'answered', 1),
               ('Q2', 'q2', 'c', 'general', 'hobby', 'public', 'curation', 'open', 2);
      INSERT INTO question_targets(id, question_id, target_kind, target_id) VALUES ('T1', 'Q1', 'card', 'CARD9');
      INSERT INTO question_answers(id, question_id, text, answered_via, card_id, created_at)
        VALUES ('A1', 'Q1', 'a', 'ui', NULL, 3);
    )SQL");
	GN_CHECK((gn::db::run_migrations(database) == std::vector<int>{ 13 }));
	GN_CHECK((column_texts(database, "SELECT id || ':' || status FROM questions ORDER BY id") == std::vector<std::string>{ "Q1:answered", "Q2:open" }));
	GN_CHECK((column_texts(database, "SELECT question_id FROM question_targets") == std::vector<std::string>{ "Q1" }));
	GN_CHECK((column_texts(database, "SELECT question_id FROM question_answers") == std::vector<std::string>{ "Q1" }));
	//子の REFERENCES は新しい questions を指したまま (RENAME で書き換わっていない)
	const auto children_sql = column_texts(database, "SELECT sql FROM sqlite_master WHERE name IN ('question_targets', 'question_answers')");
	for (const auto& sql : children_sql) GN_CHECK(sql.find("REFERENCES questions(id)") != std::string::npos);
	//discarded は status と discarded_at が揃っていないと入らない
	GN_CHECK(throws([&] { database.exec("UPDATE questions SET status = 'discarded' WHERE id = 'Q2'"); }));
	GN_CHECK(!throws([&] {
		database.exec("UPDATE questions SET status = 'discarded', discarded_at = 5, discard_reason = 'ended-session' WHERE id = 'Q2'");
	}));
}

GN_TEST_MAIN()
