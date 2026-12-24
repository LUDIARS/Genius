// Domain: cards-store
#include "categories/category_repository.hpp"

#include "domain/category_schema.hpp"

namespace gn::categories {

CategoryRepository::CategoryRepository(lapilli::sqlite::Database& database, CategoryRepositoryOptions options)
	: database_(database), clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)) {}

std::vector<domain::CardCategory> CategoryRepository::list() {
	auto statement = database_.prepare("SELECT name, description, created_at FROM card_categories ORDER BY name ASC");
	std::vector<domain::CardCategory> categories;
	statement.for_each([&](const lapilli::sqlite::Statement& row) {
		categories.push_back({ row.column_text(0), row.column_text(1), row.column_int64(2) });
	});
	return categories;
}

domain::CardCategory CategoryRepository::create(const domain::CreateCategoryInput& input) {
	domain::CardCategory category{ domain::parse_category_name(input.name), domain::parse_category_description(input.description), clock_() };
	auto statement = database_.prepare("INSERT OR IGNORE INTO card_categories(name, description, created_at) VALUES (?, ?, ?)");
	statement.bind_all(category.name, category.description, category.created_at);
	if (statement.run().changes != 1) throw CategoryExistsError(category.name);
	return category;
}

std::vector<std::string> CategoryRepository::find_unknown(std::span<const std::string> names) {
	auto exists = database_.prepare("SELECT name FROM card_categories WHERE name = ?");
	std::vector<std::string> unknown;
	for (const auto& name : names) {
		exists.bind_all(name);
		if (!exists.first([](const lapilli::sqlite::Statement&) { return true; })) unknown.push_back(name);
	}
	return unknown;
}

}
