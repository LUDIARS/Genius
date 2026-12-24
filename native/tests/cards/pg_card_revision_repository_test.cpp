// Domain: cards-store
//cards/card_revision_repository の PostgreSQL 版のテスト (PG-b)。ケースは card_revision_repository_cases.inc (SQLite 版と同じ)
#include "cards/pg_card_repository.hpp"
#include "cards/pg_card_revision_repository.hpp"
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
	gn::cards::PgCardRepository cards(gn::cards::PgCardRepositoryOptions options) { return gn::cards::PgCardRepository(session, std::move(options)); }
	gn::cards::PgCardRevisionRepository revisions(gn::cards::PgCardRevisionRepositoryOptions options) {
		return gn::cards::PgCardRevisionRepository(session, std::move(options));
	}
};

}

#include "card_revision_repository_cases.inc"

GN_TEST_MAIN()
