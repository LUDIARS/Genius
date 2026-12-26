// Domain: service-link
#include "wire/reads.hpp"

#include <cmath>
#include <string>
#include <utility>

#include <portus/json.hpp>

#include "api/dto.hpp"
#include "api/input_reader.hpp"
#include "api/query_input.hpp"
#include "embedding/types.hpp"
#include "wire/contract.hpp"

namespace gn::wire {
namespace {

using portus::Json;

constexpr std::size_t MAX_SINGLE_CALLS = 64;

json::Value from_wire(const Json& value) {
	if (value.is_null()) return {};
	if (value.is_bool()) return value.as_bool();
	if (value.is_number()) return value.as_number();
	if (value.is_string()) return value.as_string();
	if (value.is_array()) {
		json::Value::Array items;
		items.reserve(value.items().size());
		for (const Json& item : value.items()) items.push_back(from_wire(item));
		return items;
	}
	json::Value::Object members;
	members.reserve(value.members().size());
	for (const auto& [key, member] : value.members()) members.push_back({ key, from_wire(member) });
	return json::Value::object_from(std::move(members));
}

Json to_wire(const json::Value& value) {
	if (value.is_null()) return nullptr;
	if (value.is_bool()) return value.as_bool();
	if (value.is_number()) return value.as_number();
	if (value.is_string()) return value.as_string();
	if (value.is_array()) {
		Json::Array items;
		items.reserve(value.as_array().size());
		for (const json::Value& item : value.as_array()) items.push_back(to_wire(item));
		return items;
	}
	Json::Object members;
	members.reserve(value.members().size());
	for (const json::Member& member : value.members()) members.emplace_back(member.key, to_wire(member.value));
	return Json::from_members(std::move(members));
}

//transport は小数を運ばないので、0 〜 1 の値を百万分率の整数にする
Json ppm(double value) { return std::round(value * 1'000'000); }

Json wire_card(const domain::ScoredCloneCard& card) {
	Json out = to_wire(api::to_json(static_cast<const domain::CloneCard&>(card)));
	Json::Object members;
	for (const auto& [key, value] : out.members()) {
		if (key == "confidence") {
			members.emplace_back("confidencePpm", ppm(card.confidence));
		} else {
			members.emplace_back(key, value);
		}
	}
	members.emplace_back("scorePpm", ppm(card.score));
	return Json::from_members(std::move(members));
}

Json search_cards(const api::ApiServices& services, const Json& params) {
	try {
		api::InputReader reader;
		std::vector<query::QueryInput> inputs;
		inputs.push_back(api::read_query_input(reader, from_wire(params)));
		reader.throw_if_failed();
		api::assert_query_categories(services.categories, inputs);
		const query::QueryResult result = services.query.query_many(inputs).at(0);
		Json cards = Json::array();
		for (const domain::ScoredCloneCard& card : result.cards) cards.push_back(wire_card(card));
		return Json::object({ { "cards", std::move(cards) }, { "tookMs", std::round(result.took_ms) } });
	} catch (const api::ApiInputError& error) {
		throw Refused(ErrorCode::invalid_argument, false, error.what());
	} catch (const embedding::EmbeddingError&) {
		//文面に模型の接続先が入るので出さない
		throw Refused(ErrorCode::embedding_unavailable, true, "the embedding model does not answer");
	}
}

Json read_stats(const api::ApiServices& services, const Json& params) {
	if (!params.members().empty()) throw Refused(ErrorCode::invalid_argument, false, "this operation takes no parameters");
	return to_wire(api::to_json(services.stats.get()));
}

}

std::vector<celeritas::Operation> read_operations(const api::ApiServices& services, const log::WarningSink& log) {
	std::vector<celeritas::Operation> out;
	out.push_back(single_call({ .number = OperationNumber::card_search,
								  .callers = { "concordia", "actio" },
								  .at_once = SEARCHES_AT_ONCE,
								  .answer = [&services](const Json& params) { return search_cards(services, params); } },
		log));
	out.push_back(single_call({ .number = OperationNumber::service_stats_read,
								  .callers = { "memoria" },
								  .at_once = MAX_SINGLE_CALLS,
								  .answer = [&services](const Json& params) { return read_stats(services, params); } },
		log));
	return out;
}

}
