// Domain: cards-store
//categories/category_repository の PostgreSQL 版のテスト (PG-b)。ケースは category_repository_cases.inc (SQLite 版と同じ)
#include "categories/pg_category_repository.hpp"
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
	gn::categories::PgCategoryRepository categories(gn::categories::CategoryRepositoryOptions options) {
		return gn::categories::PgCategoryRepository(session, std::move(options));
	}
};

}

#include "category_repository_cases.inc"

GN_TEST_MAIN()
