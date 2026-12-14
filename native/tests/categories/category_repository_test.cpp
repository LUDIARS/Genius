//categories/category_repository の C++ 版のテスト (TS では categorize / API のテストの中で確かめている所を、ここで直接見る)
#include <string>
#include <vector>

#include "categories/category_repository.hpp"
#include "check.hpp"
#include "domain/validation_error.hpp"
#include "migrated_db.hpp"

using gn::categories::CategoryExistsError;
using gn::categories::CategoryRepository;

GN_TEST("lists the seeded vocabulary by name and reports unknown names in input order") {
	auto database = gn::test::migrated_database();
	CategoryRepository categories(database);
	const auto listed = categories.list();
	GN_CHECK(!listed.empty());
	bool has_fallback = false;
	for (std::size_t i = 0; i < listed.size(); ++i) {
		if (listed[i].name == "general") has_fallback = true;
		if (i > 0) GN_CHECK(listed[i - 1].name < listed[i].name);
	}
	GN_CHECK(has_fallback);
	const std::vector<std::string> names{ "zz-unknown", "general", "aa-unknown" };
	GN_CHECK((categories.find_unknown(names) == std::vector<std::string>{ "zz-unknown", "aa-unknown" }));
}

GN_TEST("creates a trimmed category once and refuses a duplicate") {
	auto database = gn::test::migrated_database();
	CategoryRepository categories(database, { [] { return std::int64_t{ 42 }; } });
	const auto created = categories.create({ "  ops-runbook  ", " 運用手順 " });
	GN_CHECK((created == gn::domain::CardCategory{ "ops-runbook", "運用手順", 42 }));
	GN_CHECK_THROWS_WITH(categories.create({ "ops-runbook", "again" }), CategoryExistsError, "Category already exists: ops-runbook");
	GN_CHECK_THROWS_WITH(categories.create({ std::string(65, 'x'), "too long" }), gn::domain::ValidationError, "category must be at most 64");
}

GN_TEST_MAIN()
