// Domain: http-api
#include "api/dto.hpp"
#include "api/input_reader.hpp"
#include "api/routes/routes.hpp"
#include "domain/category.hpp"

namespace gn::api {
namespace {

constexpr std::size_t MAX_BATCH_QUERIES = 50;
constexpr std::size_t MAX_QUERY_CATEGORIES = 32;
constexpr std::size_t MAX_QUERY_TEXT_LENGTH = 100'000;

query::QueryInput read_query(InputReader& reader, const json::Value& value) {
	query::QueryInput input;
	const json::Value* object = reader.object(value);
	if (object == nullptr) return input;
	input.text = reader.text(object->find("text"), MAX_QUERY_TEXT_LENGTH).value_or("");
	if (const json::Value* field = object->find("domain")) input.domain = reader.one_of(field, domain::CARD_DOMAINS);
	if (const json::Value* field = object->find("visibility")) input.visibility = reader.one_of(field, domain::CARD_VISIBILITIES);
	if (const json::Value* field = object->find("categories")) {
		if (const auto* items = reader.array(field, 1, MAX_QUERY_CATEGORIES)) {
			std::vector<std::string> names;
			for (const json::Value& item : *items) names.push_back(reader.text(&item, domain::MAX_CATEGORY_NAME_LENGTH).value_or(""));
			reader.check_size(*items, 1, MAX_QUERY_CATEGORIES);
			input.categories = std::move(names);
		}
	}
	const json::Value* k = object->find("k");
	input.k = k == nullptr ? 8 : reader.integer(k, { .min = 1, .max = 100 }).value_or(0);
	reader.reject_unknown_keys(*object, { "text", "domain", "visibility", "categories", "k" });
	return input;
}

void assert_query_categories(const ApiServices& services, const std::vector<query::QueryInput>& inputs) {
	std::vector<std::string> names;
	for (const query::QueryInput& input : inputs) {
		if (input.categories) names.insert(names.end(), input.categories->begin(), input.categories->end());
	}
	assert_known_categories(services.categories, names);
}

}

void register_query_routes(ApiRouter& router, const SharedServices& services) {
	router.add("POST", "/api/clone/query", [services](const ApiRequest& request) {
		InputReader reader;
		std::vector<query::QueryInput> inputs;
		inputs.push_back(read_query(reader, read_json(request)));
		reader.throw_if_failed();
		assert_query_categories(*services, inputs);
		return json_response(to_json(services->query.query_many(inputs).at(0)));
	});

	//何件かの検索文を 1 回の埋め込みでまとめて引く (spec/feature/clone-db.md §6)。もう何件か持っている呼び出し側のためのもの
	router.add("POST", "/api/clone/query-batch", [services](const ApiRequest& request) {
		const json::Value body = read_json(request);
		InputReader reader;
		std::vector<query::QueryInput> inputs;
		if (const json::Value* object = reader.object(body)) {
			if (const auto* items = reader.array(object->find("queries"), 1, MAX_BATCH_QUERIES)) {
				for (const json::Value& item : *items) inputs.push_back(read_query(reader, item));
				reader.check_size(*items, 1, MAX_BATCH_QUERIES);
			}
			reader.reject_unknown_keys(*object, { "queries" });
		}
		reader.throw_if_failed();
		assert_query_categories(*services, inputs);
		json::Value out = json::Value::object();
		out.set("results", list_json(services->query.query_many(inputs)));
		return json_response(out);
	});
}

}
