// Domain: cards-store
#include "categories/pg_category_repository.hpp"

#include <utility>

#include "domain/category_schema.hpp"
#include "pg/values.hpp"

namespace gn::categories {

PgCategoryRepository::PgCategoryRepository(pg::Session& session, CategoryRepositoryOptions options)
	: session_(session), clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)) {}

std::vector<domain::CardCategory> PgCategoryRepository::list() {
	const auto rows = session_.query("SELECT name, description, created_at FROM card_categories ORDER BY name COLLATE \"C\" ASC");
	std::vector<domain::CardCategory> categories;
	categories.reserve(rows.size());
	for (const auto& row : rows) {
		categories.push_back({ pg::required_text(row, 0, "name"), pg::required_text(row, 1, "description"), pg::required_int(row, 2, "created_at") });
	}
	return categories;
}

domain::CardCategory PgCategoryRepository::create(const domain::CreateCategoryInput& input) {
	domain::CardCategory category{ domain::parse_category_name(input.name), domain::parse_category_description(input.description), clock_() };
	pg::Params params;
	params.text(category.name).text(category.description).integer(category.created_at);
	const auto rows = session_.query(
		"INSERT INTO card_categories(name, description, created_at) VALUES ($1, $2, $3)\n"
		"ON CONFLICT (name) DO NOTHING RETURNING name",
		params.views());
	if (rows.size() != 1) throw CategoryExistsError(category.name);
	return category;
}

std::vector<std::string> PgCategoryRepository::find_unknown(std::span<const std::string> names) {
	std::vector<std::string> unknown;
	for (const auto& name : names) {
		if (session_.query("SELECT 1 FROM card_categories WHERE name = $1", { name }).empty()) unknown.push_back(name);
	}
	return unknown;
}

}
