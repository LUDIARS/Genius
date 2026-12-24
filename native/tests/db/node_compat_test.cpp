// Domain: persistence-schema
//Node 版 (better-sqlite3 13.0.3 + npm sqlite-vec 0.1.9) が作った DB と C++ 版の互換。
//DB は native/tests/tools/make-node-db.ts が作り、パスを環境変数で渡す (ctest の fixture):
//  GN_NODE_DB    … Node 版が全マイグレーションを当てた DB (vec の行入り)
//  GN_NODE_DB_V8 … Node 版が版 8 までを当て、旧版の行を入れた DB
//既存の data/genius.db を移行作業なしで引き継ぐための確認 (spec/plan/cpp-port.md の 4.1)
#include <array>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <tuple>
#include <vector>

#include "../check.hpp"
#include "../temp_dir.hpp"
#include "db/database.hpp"
#include "db/migrate.hpp"

namespace {

using lapilli::sqlite::BlobView;
using lapilli::sqlite::Database;
using lapilli::sqlite::Statement;

std::string env_path(const char* name) {
	const char* path = std::getenv(name);
	if (path == nullptr || *path == '\0') throw gn::test::Failure(std::string(name) + " is not set (run this through ctest)");
	return path;
}

//fixture の DB を壊さないよう、一時ディレクトリに (WAL ごと) 写して開く
std::string copy_database(const std::string& source, const gn::test::TempDir& dir) {
	const auto target = dir.file("copy.db");
	for (const char* suffix : { "", "-wal", "-shm" }) {
		const std::filesystem::path from = source + suffix;
		if (std::filesystem::exists(from)) std::filesystem::copy_file(from, target + suffix);
	}
	return target;
}

std::vector<std::uint8_t> unit2(float x, float y) {
	std::vector<float> v(1024, 0.0f);
	v[0] = x;
	v[1] = y;
	std::vector<std::uint8_t> bytes(v.size() * sizeof(float));
	for (std::size_t i = 0; i < v.size(); ++i) {
		const auto raw = std::bit_cast<std::array<std::uint8_t, sizeof(float)>>(v[i]);
		for (std::size_t b = 0; b < sizeof(float); ++b) bytes[i * sizeof(float) + b] = raw[b];
	}
	return bytes;
}

std::vector<std::string> nearest(Database& db, const std::vector<std::uint8_t>& query, int k) {
	auto statement = db.prepare("SELECT card_id FROM clone_vec WHERE embedding MATCH ? AND k = ? ORDER BY distance ASC");
	statement.bind(1, BlobView(query)).bind(2, k);
	std::vector<std::string> ids;
	statement.for_each([&](const Statement& row) { ids.push_back(row.column_text(0)); });
	return ids;
}

//sqlite_master の全行 (rootpage は DB ごとに違うので除く)。SQL の文面まで比べる
using SchemaRow = std::tuple<std::string, std::string, std::string, std::string>;
std::vector<SchemaRow> schema(Database& db) {
	std::vector<SchemaRow> rows;
	db.prepare("SELECT type, name, tbl_name, coalesce(sql, '') FROM sqlite_master ORDER BY type, name").for_each([&](const Statement& r) {
		rows.emplace_back(r.column_text(0), r.column_text(1), r.column_text(2), r.column_text(3));
	});
	return rows;
}

std::vector<std::string> strings(Database& db, const std::string& sql) {
	std::vector<std::string> values;
	db.prepare(sql).for_each([&](const Statement& r) { values.push_back(r.column_text(0)); });
	return values;
}

//違いがあれば最初の違いを示して失敗する (どの文面がずれたか分かるように)
void check_same_schema(const std::vector<SchemaRow>& actual, const std::vector<SchemaRow>& expected) {
	for (std::size_t i = 0; i < std::min(actual.size(), expected.size()); ++i) {
		if (actual[i] != expected[i]) {
			throw gn::test::Failure("schema differs at " + std::get<0>(expected[i]) + " " + std::get<1>(expected[i]) +
				"\n--- C++\n" + std::get<1>(actual[i]) + ": " + std::get<3>(actual[i]) +
				"\n--- Node\n" + std::get<1>(expected[i]) + ": " + std::get<3>(expected[i]));
		}
	}
	if (actual.size() != expected.size()) {
		throw gn::test::Failure("schema has " + std::to_string(actual.size()) + " objects, Node has " + std::to_string(expected.size()));
	}
}

}

GN_TEST("reads the migrations the Node build applied") {
	auto db = gn::db::open_database(env_path("GN_NODE_DB"), { .readonly = true, .file_must_exist = true });
	auto statement = db.prepare("SELECT max(version), count(*) FROM schema_migrations");
	const auto result = statement.first([](const Statement& row) {
		return std::pair{ row.column_int64(0), row.column_int64(1) };
	}).value();
	GN_CHECK_EQ(result.first, std::int64_t{ 13 });
	GN_CHECK_EQ(result.second, std::int64_t{ 13 });
}

GN_TEST("runs no migration on a database the Node build fully migrated") {
	gn::test::TempDir dir;
	auto db = gn::db::open_database(copy_database(env_path("GN_NODE_DB"), dir), { .file_must_exist = true });
	GN_CHECK(gn::db::run_migrations(db).empty());
}

GN_TEST("creates exactly the schema the Node build creates, down to the SQL text") {
	auto node = gn::db::open_database(env_path("GN_NODE_DB"), { .readonly = true, .file_must_exist = true });
	auto cpp = gn::db::open_database(":memory:");
	gn::db::run_migrations(cpp);
	check_same_schema(schema(cpp), schema(node));
	//マイグレーションの名前と、種にした統制語彙も同じ
	GN_CHECK(strings(cpp, "SELECT version || ' ' || name FROM schema_migrations ORDER BY version") ==
		strings(node, "SELECT version || ' ' || name FROM schema_migrations ORDER BY version"));
	GN_CHECK(strings(cpp, "SELECT name || ' ' || description FROM card_categories ORDER BY name") ==
		strings(node, "SELECT name || ' ' || description FROM card_categories ORDER BY name"));
}

GN_TEST("upgrades a version 8 database written by the Node build without losing rows") {
	gn::test::TempDir dir;
	auto db = gn::db::open_database(copy_database(env_path("GN_NODE_DB_V8"), dir), { .file_must_exist = true });
	GN_CHECK((gn::db::run_migrations(db) == std::vector<int>{ 9, 10, 11, 12, 13 }));

	auto node = gn::db::open_database(env_path("GN_NODE_DB"), { .readonly = true, .file_must_exist = true });
	check_same_schema(schema(db), schema(node));

	GN_CHECK((strings(db, "SELECT id || ':' || tags || ':' || coalesce(decided_by, 'null') FROM clone_cards") ==
		std::vector<std::string>{ "NODECARD1:[\"t\"]:null" }));
	GN_CHECK((strings(db, "SELECT id || ':' || status FROM questions") == std::vector<std::string>{ "NODEQ1:answered" }));
	GN_CHECK((strings(db, "SELECT question_id FROM question_targets") == std::vector<std::string>{ "NODEQ1" }));
	GN_CHECK((strings(db, "SELECT question_id || ':' || coalesce(answered_by, 'null') FROM question_answers") ==
		std::vector<std::string>{ "NODEQ1:null" }));
	GN_CHECK((strings(db, "SELECT card_id || ':' || rating FROM card_feedback") == std::vector<std::string>{ "NODECARD1:good" }));
	std::size_t violations = 0;
	db.prepare("PRAGMA foreign_key_check").for_each([&](const Statement&) { ++violations; });
	GN_CHECK_EQ(violations, std::size_t{ 0 });
}

GN_TEST("runs KNN over vectors the Node build stored") {
	auto db = gn::db::open_database(env_path("GN_NODE_DB"), { .readonly = true, .file_must_exist = true });
	const auto ids = nearest(db, unit2(1.0f, 0.0f), 2);
	GN_CHECK_EQ(ids.size(), std::size_t{ 2 });
	GN_CHECK_EQ(ids[0], std::string("node-a"));
	GN_CHECK_EQ(ids[1], std::string("node-c"));
}

GN_TEST("writes a vector next to the Node rows and finds it") {
	gn::test::TempDir dir;
	auto db = gn::db::open_database(copy_database(env_path("GN_NODE_DB"), dir), { .file_must_exist = true });
	const auto blob = unit2(0.0f, 1.0f);
	db.prepare("INSERT INTO clone_vec(card_id, embedding) VALUES (?, ?)").bind_all(std::string("cpp-b"), BlobView(blob)).run();
	const auto ids = nearest(db, unit2(0.0f, 1.0f), 2);
	GN_CHECK_EQ(ids.size(), std::size_t{ 2 });
	//node-b と cpp-b は同じベクトル (距離 0)。順は問わない
	GN_CHECK((ids[0] == "node-b" && ids[1] == "cpp-b") || (ids[0] == "cpp-b" && ids[1] == "node-b"));
}

GN_TEST_MAIN()
