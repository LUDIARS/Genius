// Domain: http-api
#include "api/dto.hpp"
#include "api/input_reader.hpp"
#include "api/routes/routes.hpp"

namespace gn::api {

void register_stats_routes(ApiRouter& router, const SharedServices& services) {
	router.add("GET", "/api/clone/stats", [services](const ApiRequest&) { return json_response(to_json(services->stats.get())); });

	router.add("GET", "/api/clone/export", [services](const ApiRequest& request) {
		//絞り込みの綴りを間違えたとき、黙って全部を書き出さない
		InputReader reader;
		reader.reject_unknown_keys(request.query, { "visibility", "category" });
		reader.throw_if_failed();
		const json::Value* visibility = request.query.find("visibility");
		if (visibility == nullptr || visibility->as_string() != "public") return error_response("visibility=public is required", 400);
		std::optional<std::string> category;
		if (const json::Value* value = request.query.find("category")) {
			category = value->as_string();
			assert_known_categories(services->categories, { *category });
		}
		json::Value body = json::Value::object();
		body.set("cards", list_json(services->stats.export_public(category)));
		return json_response(body);
	});
}

}
