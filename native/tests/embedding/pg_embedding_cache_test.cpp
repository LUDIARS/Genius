// Domain: embedding
//埋め込みの記憶の PostgreSQL 版のテスト (PG-c)。ケースは embedding_cache_cases.inc (SQLite 版と同じ)
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "embedding/pg_embedding_cache.hpp"
#include "pg/migrate.hpp"
#include "pg/values.hpp"
#include "pg_test_database.hpp"
#include "text/ascii_integer.hpp"

namespace {

std::string hex(const std::vector<std::uint8_t>& bytes) {
	constexpr char digits[] = "0123456789abcdef";
	std::string out;
	for (const auto byte : bytes) {
		out += digits[byte >> 4];
		out += digits[byte & 0x0F];
	}
	return out;
}

struct Fixture {
	gn::test::TestSchema schema;
	std::unique_ptr<portus::DbPool> pool = migrated_pool(schema);
	gn::pg::Session session{ *pool };

	static std::unique_ptr<portus::DbPool> migrated_pool(const gn::test::TestSchema& schema) {
		auto pool = schema.pool();
		(void)gn::pg::run_pg_migrations(*pool);
		return pool;
	}
	gn::embedding::PgEmbeddingCache cache(gn::embedding::EmbeddingCacheOptions options) { return gn::embedding::PgEmbeddingCache(session, std::move(options)); }
	void insert_raw_entry(const std::string& model, int dim, int version, const std::string& sha256, const std::vector<std::uint8_t>& bytes,
		std::int64_t created_at) {
		gn::pg::Params params;
		params.text(model).integer(dim).integer(version).text(sha256).text(hex(bytes)).integer(created_at);
		session.execute("INSERT INTO embedding_cache(model, dim, format_version, text_sha256, embedding, created_at) "
						"VALUES ($1, $2, $3, $4, decode($5, 'hex'), $6)",
			params.views());
	}
	std::vector<std::uint8_t> raw_entry_bytes(const std::string& model, int dim, const std::string& text) {
		gn::pg::Params params;
		params.text(model).integer(dim).text(gn::embedding::embedding_text_hash(text));
		const std::string value = session.query("SELECT encode(embedding, 'hex') FROM embedding_cache WHERE model = $1 AND dim = $2 AND text_sha256 = $3",
			params.views()).at(0).at(0).value();
		std::vector<std::uint8_t> bytes;
		for (std::size_t i = 0; i + 1 < value.size(); i += 2) bytes.push_back(gn::text::parse_ascii_integer<std::uint8_t>(std::string_view(value).substr(i, 2), 16).value());
		return bytes;
	}
};

}

#include "embedding_cache_cases.inc"

GN_TEST_MAIN()
