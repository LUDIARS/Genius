// Domain: embedding
//test/vector-store.test.ts の移植 (PostgreSQL 版、pgvector、PG-c)。ケースは vector_store_cases.inc (SQLite 版と同じ)
#include <string>

#include "cards/pg_card_repository.hpp"
#include "embedding/pg_vector_store.hpp"
#include "embedding/pg_vector_text.hpp"
#include "pg/migrate.hpp"
#include "pg_test_database.hpp"

namespace {

struct Fixture {
	gn::test::TestSchema schema;
	std::unique_ptr<portus::DbPool> pool = migrated_pool(schema);
	gn::pg::Session session{ *pool };
	int sequence = 0;
	gn::cards::PgCardRepository cards{ session, { [this] { return "card-" + std::to_string(++sequence); }, [this] { return std::int64_t{ sequence }; } } };
	gn::embedding::PgVectorStore vectors{ session };

	static std::unique_ptr<portus::DbPool> migrated_pool(const gn::test::TestSchema& schema) {
		auto pool = schema.pool();
		(void)gn::pg::run_pg_migrations(*pool);
		return pool;
	}
	gn::embedding::PgVectorStore make_store(int dimension) { return gn::embedding::PgVectorStore(session, dimension); }
	gn::domain::CloneCard make(const std::string& domain, const std::string& visibility, const std::string& name, double confidence) {
		gn::domain::CreateCardInput in;
		in.domain = domain;
		in.visibility = visibility;
		in.situation = name + " situation";
		in.judgment = name + " judgment";
		in.rationale = name + " rationale";
		in.confidence = confidence;
		in.source_ref = "memory:" + name;
		return cards.create(in);
	}
};

}

#include "vector_store_cases.inc"

//--- PostgreSQL 版だけのケース ---

GN_TEST("refuses values that round to infinity in float32 before sending them") {
	Fixture f;
	const auto card = f.make("work", "public", "one", 1);
	Vector huge = vector(1, 0);
	huge[3] = 1e300;
	GN_CHECK_THROWS_WITH(f.vectors.insert(card.id, huge), gn::embedding::EmbeddingError, "embedding[3] does not fit in float32");
	GN_CHECK_EQ(f.vectors.count(), std::int64_t{ 0 });
}

GN_TEST("writes float32-rounded values that pgvector reads back unchanged") {
	Fixture f;
	const auto card = f.make("work", "public", "one", 1);
	Vector value = vector(0.1, -2.5);
	value[7] = 1e-40;	//float32 の非正規数
	f.vectors.insert(card.id, value);
	const auto stored = gn::embedding::parse_pgvector_text(
		f.session.query("SELECT embedding::text FROM clone_vec WHERE card_id = $1", { card.id }).at(0).at(0).value(), 1024);
	GN_CHECK_EQ(stored[0], static_cast<double>(0.1F));
	GN_CHECK_EQ(stored[1], -2.5);
	GN_CHECK_EQ(stored[7], static_cast<double>(static_cast<float>(1e-40)));
}

GN_TEST_MAIN()
