// Domain: embedding
//test/reembed.test.ts の移植 (PostgreSQL 版、PG-c)。ケースは reembed_cases.inc (SQLite 版と同じ)
#include "cards/pg_card_repository.hpp"
#include "embedding/pg_embedding_cache.hpp"
#include "embedding/pg_model_registry.hpp"
#include "embedding/pg_reembed.hpp"
#include "embedding/pg_vector_store.hpp"
#include "pg/migrate.hpp"
#include "pg_test_database.hpp"

namespace {

struct Fixture {
	gn::test::TestSchema schema;
	std::unique_ptr<portus::DbPool> pool = migrated_pool(schema);
	gn::pg::Session session{ *pool };
	int id = 0;
	gn::cards::PgCardRepository cards{ session, { [this] { return "card-" + std::to_string(++id); }, [this] { return std::int64_t{ id }; } } };
	gn::embedding::PgEmbeddingCache cache{ session, { [] { return std::int64_t{ 1 }; } } };
	gn::embedding::PgEmbeddingModelRegistry models{ session };
	gn::embedding::PgVectorStore vectors{ session };

	static std::unique_ptr<portus::DbPool> migrated_pool(const gn::test::TestSchema& schema) {
		auto pool = schema.pool();
		(void)gn::pg::run_pg_migrations(*pool);
		return pool;
	}
	gn::embedding::PgReembedService service(gn::embedding::EmbeddingClient& client, gn::embedding::ReembedOptions options) {
		return gn::embedding::PgReembedService(session, cards, cache, client, models, vectors, options);
	}
};

}

#include "reembed_cases.inc"

GN_TEST_MAIN()
