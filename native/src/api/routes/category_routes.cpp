// Domain: http-api
#include <algorithm>

#include "api/dto.hpp"
#include "api/input_reader.hpp"
#include "api/routes/routes.hpp"
#include "categories/category_repository.hpp"
#include "domain/category.hpp"

namespace gn::api {

void assert_known_categories(const CategoriesApi& categories, const std::vector<std::string>& names) {
	std::vector<std::string> distinct;
	for (const std::string& name : names) {
		if (std::ranges::find(distinct, name) == distinct.end()) distinct.push_back(name);
	}
	if (distinct.empty()) return;
	std::string unknown;
	for (const std::string& name : categories.find_unknown(distinct)) unknown += (unknown.empty() ? "" : ", ") + name;
	if (!unknown.empty()) throw ApiInputError("Unknown categories: " + unknown);
}

void register_category_routes(ApiRouter& router, const SharedServices& services) {
	router.add("GET", "/api/clone/categories", [services](const ApiRequest&) {
		json::Value body = json::Value::object();
		body.set("categories", list_json(services->categories.list()));
		return json_response(body);
	});

	//カテゴリは足せるが消せない (カードが参照し続ける)
	router.add("POST", "/api/clone/categories", [services](const ApiRequest& request) {
		const json::Value body = read_json(request);
		InputReader reader;
		domain::CreateCategoryInput input;
		if (const json::Value* object = reader.object(body)) {
			input.name = reader.text(object->find("name"), domain::MAX_CATEGORY_NAME_LENGTH).value_or("");
			input.description = reader.text(object->find("description"), domain::MAX_CATEGORY_DESCRIPTION_LENGTH).value_or("");
			reader.reject_unknown_keys(*object, { "name", "description" });
		}
		reader.throw_if_failed();
		try {
			return json_response(to_json(services->categories.create(input)), 201);
		} catch (const categories::CategoryExistsError& error) {
			return error_response(error.what(), 409);
		}
	});
}

}
