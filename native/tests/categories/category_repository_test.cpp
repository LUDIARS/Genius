// Domain: cards-store
//categories/category_repository の SQLite 版のテスト。ケースは category_repository_cases.inc
#include <lapilli/sqlite.hpp>

#include "categories/category_repository.hpp"
#include "migrated_db.hpp"

namespace {

struct Fixture {
	lapilli::sqlite::Database database = gn::test::migrated_database();
	gn::categories::CategoryRepository categories(gn::categories::CategoryRepositoryOptions options) {
		return gn::categories::CategoryRepository(database, std::move(options));
	}
};

}

#include "category_repository_cases.inc"

GN_TEST_MAIN()
