// Domain: embedding
//test/embedding-client.test.ts のうち埋め込みの記憶のケースの移植 (SQLite 版)。DB を使うケースは embedding_cache_cases.inc
//Ollama のクライアントのケースは ollama_client_test.cpp
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "embedding/embedding_cache.hpp"
#include "embedding/vector_codec.hpp"
#include "migrated_db.hpp"

namespace {

struct Fixture {
	lapilli::sqlite::Database database = gn::test::migrated_database();
	gn::embedding::EmbeddingCache cache(gn::embedding::EmbeddingCacheOptions options) { return gn::embedding::EmbeddingCache(database, std::move(options)); }
	void insert_raw_entry(const std::string& model, int dim, int version, const std::string& sha256, const std::vector<std::uint8_t>& bytes,
		std::int64_t created_at) {
		auto statement = database.prepare(
			"INSERT INTO embedding_cache(model, dim, format_version, text_sha256, embedding, created_at) VALUES (?, ?, ?, ?, ?, ?)");
		statement.bind_all(model, dim, version, sha256, bytes, created_at);
		statement.run();
	}
	std::vector<std::uint8_t> raw_entry_bytes(const std::string& model, int dim, const std::string& text) {
		auto statement = database.prepare("SELECT embedding FROM embedding_cache WHERE model = ? AND dim = ? AND text_sha256 = ?");
		statement.bind_all(model, dim, gn::embedding::embedding_text_hash(text));
		return statement.first([](const lapilli::sqlite::Statement& row) { return row.column_blob(0); }).value();
	}
};

}

#include "embedding_cache_cases.inc"

//--- DB を使わないケース (C++ 版で足した) ---

GN_TEST("hashes text with SHA-256 like the Node build") {
	//TS のテストが使う "alpha" の SHA-256 と同じ値
	GN_CHECK_EQ(gn::embedding::embedding_text_hash("alpha"), std::string("8ed3f6ad685b959ead7022518e1af76cd816f8e8ec7ccdda1ed4018e8f2223f8"));
}

GN_TEST("encodes float32 little-endian and maps out-of-range values to infinity like writeFloatLE") {
	const auto bytes = gn::embedding::encode_vector({ 1.0, -2.5 }, 2);
	GN_CHECK((bytes == std::vector<std::uint8_t>{ 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x20, 0xC0 }));
	GN_CHECK((gn::embedding::decode_vector(bytes, 2) == Vector{ 1.0, -2.5 }));
	//float の範囲を超える有限の double は ±Infinity として保存され、読むときに有限でないとして落ちる
	const auto huge = gn::embedding::encode_vector({ 1e300, -1e300 }, 2);
	GN_CHECK((huge == std::vector<std::uint8_t>{ 0x00, 0x00, 0x80, 0x7F, 0x00, 0x00, 0x80, 0xFF }));
	GN_CHECK_THROWS_WITH(gn::embedding::decode_vector(huge, 2), EmbeddingError, "cached embedding[0] must be a finite number");
	//FLT_MAX をわずかに超える値は FLT_MAX へ丸まる
	const double just_above = static_cast<double>(std::numeric_limits<float>::max()) * (1 + 1e-9);
	GN_CHECK_EQ(gn::embedding::decode_vector(gn::embedding::encode_vector({ just_above, 0 }, 2), 2)[0],
		static_cast<double>(std::numeric_limits<float>::max()));
}

GN_TEST_MAIN()
