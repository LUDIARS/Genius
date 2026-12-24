// Domain: persistence-schema
//gn::db::open_database (src/db/database.ts の移植) と sqlite-vec の静的登録
//移植元に専用の TS テストは無い (openDatabase は test/db-migrations.test.ts などが前提として使う)。
//Node 版の openDatabase が設定する PRAGMA と vec0 の振る舞いをここで固定する
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "../check.hpp"
#include "../temp_dir.hpp"
#include "db/database.hpp"
#include "db/sqlite_vec.hpp"

namespace {

using lapilli::sqlite::BlobView;
using lapilli::sqlite::Database;
using lapilli::sqlite::Statement;

std::string pragma_text(Database& db, const std::string& name) {
	auto statement = db.prepare("PRAGMA " + name);
	return statement.first([](const Statement& row) { return row.column_text(0); }).value();
}

std::int64_t pragma_int(Database& db, const std::string& name) {
	auto statement = db.prepare("PRAGMA " + name);
	return statement.first([](const Statement& row) { return row.column_int64(0); }).value();
}

//Node 版の encodeVector と同じ: float32 のリトルエンディアン (x86 / ARM の既定の並び)
std::vector<std::uint8_t> encode(const std::vector<float>& values) {
	std::vector<std::uint8_t> bytes(values.size() * sizeof(float));
	for (std::size_t i = 0; i < values.size(); ++i) {
		const auto raw = std::bit_cast<std::array<std::uint8_t, sizeof(float)>>(values[i]);
		for (std::size_t b = 0; b < sizeof(float); ++b) bytes[i * sizeof(float) + b] = raw[b];
	}
	return bytes;
}

//1024 次元 (migration 001 の clone_vec と同じ) で、先頭の 2 成分だけを持つベクトル
std::vector<float> unit2(float x, float y) {
	std::vector<float> v(1024, 0.0f);
	v[0] = x;
	v[1] = y;
	return v;
}

}

GN_TEST("registers sqlite-vec v0.1.9, the same version as the Node build") {
	auto db = gn::db::open_database(":memory:");
	GN_CHECK_EQ(gn::db::sqlite_vec_version(db), std::string("v0.1.9"));
}

GN_TEST("uses the SQLite 3.53.4 amalgamation that better-sqlite3 13.0.3 compiles") {
	auto db = gn::db::open_database(":memory:");
	auto statement = db.prepare("SELECT sqlite_version()");
	GN_CHECK_EQ(statement.first([](const Statement& row) { return row.column_text(0); }).value(), std::string("3.53.4"));
}

GN_TEST("sets foreign_keys, busy_timeout and WAL like openDatabase") {
	gn::test::TempDir dir;
	auto db = gn::db::open_database(dir.file("genius.db"));
	GN_CHECK_EQ(pragma_int(db, "foreign_keys"), std::int64_t{ 1 });
	GN_CHECK_EQ(pragma_int(db, "busy_timeout"), std::int64_t{ 5000 });
	GN_CHECK_EQ(pragma_text(db, "journal_mode"), std::string("wal"));
}

GN_TEST("creates the parent directory of a writable database") {
	gn::test::TempDir dir;
	const auto filename = gn::db::database_filename(dir.file("nested/data"));
	GN_CHECK(!std::filesystem::exists(dir.path() / "nested"));
	auto db = gn::db::open_database(filename);
	GN_CHECK(std::filesystem::exists(filename));
	GN_CHECK_EQ(std::filesystem::path(filename).filename().string(), std::string("genius.db"));
}

GN_TEST("does not create a missing file when fileMustExist or readonly") {
	gn::test::TempDir dir;
	const auto filename = dir.file("missing.db");
	GN_CHECK_THROWS(gn::db::open_database(filename, { .readonly = false, .file_must_exist = true }));
	GN_CHECK_THROWS(gn::db::open_database(filename, { .readonly = true, .file_must_exist = false }));
	GN_CHECK(!std::filesystem::exists(filename));
}

GN_TEST("a readonly connection rejects writes") {
	gn::test::TempDir dir;
	const auto filename = dir.file("genius.db");
	{
		auto writer = gn::db::open_database(filename);
		writer.exec("CREATE TABLE t (x INTEGER)");
	}
	auto reader = gn::db::open_database(filename, { .readonly = true });
	GN_CHECK_THROWS(reader.exec("INSERT INTO t VALUES (1)"));
}

GN_TEST("vec0 KNN and vec_distance_cosine work on the clone_vec schema") {
	auto db = gn::db::open_database(":memory:");
	//migration 001 の DDL のまま
	db.exec("CREATE VIRTUAL TABLE IF NOT EXISTS clone_vec USING vec0(card_id TEXT PRIMARY KEY, embedding float[1024])");
	auto insert = db.prepare("INSERT INTO clone_vec(card_id, embedding) VALUES (?, ?)");
	const std::vector<std::pair<std::string, std::vector<float>>> rows = {
		{ "a", unit2(1.0f, 0.0f) }, { "b", unit2(0.0f, 1.0f) }, { "c", unit2(0.9f, 0.1f) },
	};
	for (const auto& [id, vector] : rows) {
		const auto blob = encode(vector);
		insert.bind_all(id, BlobView(blob)).run();
	}

	const auto query = encode(unit2(1.0f, 0.0f));
	auto knn = db.prepare(
		"SELECT card_id, distance, vec_distance_cosine(embedding, ?1) FROM clone_vec "
		"WHERE embedding MATCH ?1 AND k = ?2 ORDER BY distance ASC");
	knn.bind(1, BlobView(query)).bind(2, 2);
	std::vector<std::string> ids;
	std::vector<double> cosine;
	knn.for_each([&](const Statement& row) {
		ids.push_back(row.column_text(0));
		cosine.push_back(row.column_double(2));
	});
	GN_CHECK_EQ(ids.size(), std::size_t{ 2 });
	GN_CHECK_EQ(ids[0], std::string("a"));
	GN_CHECK_EQ(ids[1], std::string("c"));
	GN_CHECK(std::fabs(cosine[0]) < 1e-6);
	GN_CHECK(std::fabs(cosine[1] - (1.0 - 0.9 / std::sqrt(0.82))) < 1e-5);
}

GN_TEST("vec0 rejects a vector of the wrong dimension instead of storing it") {
	auto db = gn::db::open_database(":memory:");
	db.exec("CREATE VIRTUAL TABLE clone_vec USING vec0(card_id TEXT PRIMARY KEY, embedding float[1024])");
	const auto short_blob = encode(std::vector<float>(1023, 0.5f));
	auto insert = db.prepare("INSERT INTO clone_vec(card_id, embedding) VALUES (?, ?)");
	GN_CHECK_THROWS(insert.bind_all(std::string("x"), BlobView(short_blob)).run());
}

GN_TEST("load_extension is not available (sqlite-vec is linked statically)") {
	auto db = gn::db::open_database(":memory:");
	GN_CHECK_THROWS(db.exec("SELECT load_extension('vec0')"));
}

GN_TEST_MAIN()
