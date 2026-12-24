// Domain: cards-store
//test/cards-repository.test.ts の移植 (PostgreSQL 版、PG-b)。ケースは card_repository_cases.inc (SQLite 版と同じ)
#include <string>

#include "cards/pg_card_repository.hpp"
#include "pg/errors.hpp"
#include "pg/migrate.hpp"
#include "pg_test_database.hpp"

namespace {

struct Fixture {
	gn::test::TestSchema schema;
	std::unique_ptr<portus::DbPool> pool = migrated_pool(schema);
	gn::pg::Session session{ *pool };
	int id = 0;
	std::int64_t now = 100;
	gn::cards::PgCardRepository repository{ session, { [this] { return "card-" + std::to_string(++id); }, [this] { return ++now; } } };

	static std::unique_ptr<portus::DbPool> migrated_pool(const gn::test::TestSchema& schema) {
		auto pool = schema.pool();
		(void)gn::pg::run_pg_migrations(*pool);
		return pool;
	}

	std::string raw_tags(const std::string& card_id) { return session.query("SELECT tags FROM clone_cards WHERE id = $1", { card_id }).at(0).at(0).value(); }
};

}

#include "card_repository_cases.inc"

//--- PostgreSQL 版だけのケース ---

GN_TEST("write_version sees commits from another connection but not rolled-back writes") {
	Fixture f;
	gn::pg::Session other_session(*f.pool);
	int other_id = 0;
	gn::cards::PgCardRepository other{ other_session, { [&other_id] { return "other-" + std::to_string(++other_id); }, [] { return std::int64_t{ 1 }; } } };
	const std::string before = f.repository.write_version();
	other.create(input());
	const std::string after_commit = f.repository.write_version();
	GN_CHECK(after_commit != before);

	auto rolled_back = input();
	rolled_back.source_ref = "memory:rolled-back.md";
	GN_CHECK_THROWS_WITH(other_session.transaction([&] {
		other.create(rolled_back);
		throw std::runtime_error("abort on purpose");
	}), std::runtime_error, "abort on purpose");
	GN_CHECK_EQ(f.repository.write_version(), after_commit);
	GN_CHECK_EQ(f.repository.count(), std::int64_t{ 1 });
}

GN_TEST("a duplicate source_ref is rejected by the unique index with its name") {
	Fixture f;
	f.repository.create(input());
	try {
		f.repository.create(input());
		throw gn::test::Failure("expected a unique violation");
	} catch (const gn::pg::StatementRejected& error) {
		GN_CHECK_EQ(error.sqlstate(), std::string("23505"));
		GN_CHECK_EQ(error.constraint(), std::string("idx_clone_cards_source_ref"));
	}
	GN_CHECK_EQ(f.repository.count(), std::int64_t{ 1 });
}

GN_TEST_MAIN()
