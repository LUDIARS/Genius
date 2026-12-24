// Domain: embedding
//embedding/model_registry の PostgreSQL 版のテスト (PG-c)。ケースは model_registry_cases.inc (SQLite 版と同じ)
#include "embedding/pg_model_registry.hpp"
#include "pg/migrate.hpp"
#include "pg_test_database.hpp"

namespace {

struct Fixture {
	gn::test::TestSchema schema;
	std::unique_ptr<portus::DbPool> pool = migrated_pool(schema);
	gn::pg::Session session{ *pool };

	static std::unique_ptr<portus::DbPool> migrated_pool(const gn::test::TestSchema& schema) {
		auto pool = schema.pool();
		(void)gn::pg::run_pg_migrations(*pool);
		return pool;
	}
	gn::embedding::PgEmbeddingModelRegistry registry() { return gn::embedding::PgEmbeddingModelRegistry(session); }
};

}

#include "model_registry_cases.inc"

GN_TEST_MAIN()
