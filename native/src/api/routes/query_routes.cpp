// Domain: http-api
#include "api/dto.hpp"
#include "api/input_reader.hpp"
#include "api/query_input.hpp"
#include "api/routes/routes.hpp"

namespace gn::api {
namespace {

constexpr std::size_t MAX_BATCH_QUERIES = 50;
}

void register_query_routes(ApiRouter& router, const SharedServices& services) {
	router.add("POST", "/api/clone/query", [services](const ApiRequest& request) {
		InputReader reader;
		std::vector<query::QueryInput> inputs;
		inputs.push_back(read_query_input(reader, read_json(request)));
		reader.throw_if_failed();
		assert_query_categories(services->categories, inputs);
		return json_response(to_json(services->query.query_many(inputs).at(0)));
	});

	//何件かの検索文を 1 回の埋め込みでまとめて引く (spec/feature/clone-db.md §6)。もう何件か持っている呼び出し側のためのもの
	router.add("POST", "/api/clone/query-batch", [services](const ApiRequest& request) {
		const json::Value body = read_json(request);
		InputReader reader;
		std::vector<query::QueryInput> inputs;
		if (const json::Value* object = reader.object(body)) {
			if (const auto* items = reader.array(object->find("queries"), 1, MAX_BATCH_QUERIES)) {
				for (const json::Value& item : *items) inputs.push_back(read_query_input(reader, item));
				reader.check_size(*items, 1, MAX_BATCH_QUERIES);
			}
			reader.reject_unknown_keys(*object, { "queries" });
		}
		reader.throw_if_failed();
		assert_query_categories(services->categories, inputs);
		json::Value out = json::Value::object();
		out.set("results", list_json(services->query.query_many(inputs)));
		return json_response(out);
	});
}

}
