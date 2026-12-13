//Node 版 (better-sqlite3 13.0.3 + npm sqlite-vec 0.1.9) が作った DB を C++ 版がそのまま開けること。
//DB は native/tests/tools/make-node-db.ts が作り、パスを環境変数 GN_NODE_DB で渡す (ctest の fixture)。
//既存の data/genius.db を移行作業なしで引き継ぐための確認 (spec/plan/cpp-port.md の 4.1)
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "../check.hpp"
#include "db/database.hpp"

namespace {

using lapilli::sqlite::BlobView;
using lapilli::sqlite::Database;
using lapilli::sqlite::Statement;

std::string node_db_path() {
	const char* path = std::getenv("GN_NODE_DB");
	if (path == nullptr || *path == '\0') throw gn::test::Failure("GN_NODE_DB is not set (run this through ctest)");
	return path;
}

std::vector<std::uint8_t> unit2(float x, float y) {
	std::vector<float> v(1024, 0.0f);
	v[0] = x;
	v[1] = y;
	std::vector<std::uint8_t> bytes(v.size() * sizeof(float));
	for (std::size_t i = 0; i < v.size(); ++i) {
		const auto* raw = reinterpret_cast<const std::uint8_t*>(&v[i]);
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

}

GN_TEST("reads the migrations the Node build applied") {
	auto db = gn::db::open_database(node_db_path(), { .readonly = true, .file_must_exist = true });
	auto statement = db.prepare("SELECT max(version), count(*) FROM schema_migrations");
	const auto result = statement.first([](const Statement& row) {
		return std::pair{ row.column_int64(0), row.column_int64(1) };
	}).value();
	GN_CHECK_EQ(result.first, std::int64_t{ 13 });
	GN_CHECK_EQ(result.second, std::int64_t{ 13 });
}

GN_TEST("runs KNN over vectors the Node build stored") {
	auto db = gn::db::open_database(node_db_path(), { .readonly = true, .file_must_exist = true });
	const auto ids = nearest(db, unit2(1.0f, 0.0f), 2);
	GN_CHECK_EQ(ids.size(), std::size_t{ 2 });
	GN_CHECK_EQ(ids[0], std::string("node-a"));
	GN_CHECK_EQ(ids[1], std::string("node-c"));
}

GN_TEST("writes a vector next to the Node rows and finds it") {
	auto db = gn::db::open_database(node_db_path(), { .readonly = false, .file_must_exist = true });
	const auto blob = unit2(0.0f, 1.0f);
	db.prepare("INSERT INTO clone_vec(card_id, embedding) VALUES (?, ?)").bind_all(std::string("cpp-b"), BlobView(blob)).run();
	const auto ids = nearest(db, unit2(0.0f, 1.0f), 2);
	GN_CHECK_EQ(ids.size(), std::size_t{ 2 });
	//node-b と cpp-b は同じベクトル (距離 0)。順は問わない
	GN_CHECK((ids[0] == "node-b" && ids[1] == "cpp-b") || (ids[0] == "cpp-b" && ids[1] == "node-b"));
}

GN_TEST_MAIN()
