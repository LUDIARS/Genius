//categories/category_repository のテストのケース (TS では categorize / API のテストの中で確かめている所を、ここで直接見る)。
//SQLite 版と PostgreSQL 版が同じケースを通す。読み込む側が先に Fixture を定義する: categories({ clock }) が repository を返す
#include <string>
#include <vector>

#include "check.hpp"
#include "domain/validation_error.hpp"

using gn::categories::CategoryExistsError;

GN_TEST("lists the seeded vocabulary by name and reports unknown names in input order") {
	Fixture f;
	auto categories = f.categories({});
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
	Fixture f;
	auto categories = f.categories({ [] { return std::int64_t{ 42 }; } });
	const auto created = categories.create({ "  ops-runbook  ", " 運用手順 " });
	GN_CHECK((created == gn::domain::CardCategory{ "ops-runbook", "運用手順", 42 }));
	GN_CHECK_THROWS_WITH(categories.create({ "ops-runbook", "again" }), CategoryExistsError, "Category already exists: ops-runbook");
	GN_CHECK_THROWS_WITH(categories.create({ std::string(65, 'x'), "too long" }), gn::domain::ValidationError, "category must be at most 64");
}

//--- SQLite 版と PostgreSQL 版で結果が揃うことを見るケース (C++ 版で足した) ---

GN_TEST("seeds the same nine categories and lists names in byte order") {
	Fixture f;
	auto categories = f.categories({});
	std::vector<std::string> seeded;
	for (const auto& category : categories.list()) seeded.push_back(category.name);
	GN_CHECK((seeded == std::vector<std::string>{ "data-privacy", "delegation", "general", "impl-design", "issue-discovery", "ops-lifecycle",
		"review", "workflow", "writing" }));
	categories.create({ "Zeta", "z" });
	categories.create({ "ébène", "e" });
	const auto listed = categories.list();
	GN_CHECK_EQ(listed.front().name, std::string("Zeta"));	//大文字は小文字より前 (バイト順)
	GN_CHECK_EQ(listed.back().name, std::string("ébène"));	//非 ASCII は ASCII より後
}
