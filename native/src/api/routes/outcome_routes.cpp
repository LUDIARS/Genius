// Domain: http-api
//outcome の記入・照会と席別の一致率 (spec/feature/judgment-outcome.md §2・§5)
//  本文 (採用した判断・実際の結果) は判断者の自由文なので、公開の書き出しには出さない
//@implements SPEC-GENIUS-OUTCOME-RECORD
//@implements SPEC-GENIUS-OUTCOME-STATS
#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "api/dto.hpp"
#include "api/routes/route_support.hpp"
#include "api/routes/routes.hpp"
#include "text/js_date.hpp"
#include "text/js_number.hpp"

namespace gn::api {
namespace {

using json::Value;

constexpr double MAX_SAFE_INTEGER = 9007199254740991.0;

struct OutcomeRequest {
	domain::RecordOutcomeInput input;
	std::string via = "api";
};

OutcomeRequest read_outcome(const Value& body) {
	InputReader reader;
	OutcomeRequest request;
	if (const Value* object = reader.object(body)) {
		request.input.adopted_decision = reader.text(object->find("adoptedDecision"), domain::MAX_OUTCOME_TEXT_LENGTH).value_or("");
		request.input.actual_result = reader.text(object->find("actualResult"), domain::MAX_OUTCOME_TEXT_LENGTH).value_or("");
		request.input.verdict = reader.one_of(object->find("verdict"), domain::OUTCOME_VERDICTS).value_or("");
		request.input.recorded_by = reader.text(object->find("recordedBy"), domain::MAX_DECISION_AUTHOR_LENGTH).value_or("");
		//discord は「結果は?」の配信だけが使うので、HTTP からは受けない
		if (const Value* value = object->find("via")) request.via = reader.one_of(value, domain::CARD_CHANGE_ORIGINS).value_or("");
		reader.reject_unknown_keys(*object, { "adoptedDecision", "actualResult", "verdict", "recordedBy", "via" });
	}
	reader.throw_if_failed();
	return request;
}

//epoch ms の整数か、ISO 8601 の日付・日時
std::optional<std::int64_t> read_instant(InputReader& reader, const Value* value) {
	const std::optional<std::string> raw = reader.text(value, std::nullopt);
	if (!raw) return std::nullopt;
	const bool digits = std::ranges::all_of(*raw, [](char c) { return c >= '0' && c <= '9'; });
	const std::optional<double> instant = digits ? text::js_string_to_number(*raw) : text::js_date_parse(*raw);
	if (!instant || !std::isfinite(*instant) || std::trunc(*instant) != *instant || *instant < 0 || *instant > MAX_SAFE_INTEGER) {
		reader.fail("Invalid instant: " + *raw);
		return std::nullopt;
	}
	return static_cast<std::int64_t>(*instant);
}

}

void register_outcome_routes(ApiRouter& router, const SharedServices& services) {
	router.add("PUT", "/api/clone/cards/:id/outcome", [services](const ApiRequest& request) {
		const OutcomeRequest input = read_outcome(read_json(request));
		return card_scoped([&] { return json_response(to_json(services->outcome.record(request.param("id"), input.input, input.via))); });
	});

	//まだ書かれていなければ 200 と null。404 はカードが無いときだけ
	router.add("GET", "/api/clone/cards/:id/outcome", [services](const ApiRequest& request) {
		return card_scoped([&] {
			const std::optional<domain::CardOutcome> outcome = services->outcome.get(request.param("id"));
			Value body = Value::object();
			body.set("outcome", outcome ? to_json(*outcome) : Value());
			return json_response(body);
		});
	});

	router.add("GET", "/api/clone/stats/outcome", [services](const ApiRequest& request) {
		InputReader reader;
		outcome::OutcomeStatsQuery query;
		if (const Value* value = request.query.find("seat")) query.seat = reader.one_of(value, domain::JUDGMENT_SEATS);
		if (const Value* value = request.query.find("from")) query.from = read_instant(reader, value);
		if (const Value* value = request.query.find("to")) query.to = read_instant(reader, value);
		reader.reject_unknown_keys(request.query, { "seat", "from", "to" });
		reader.throw_if_failed();
		try {
			return json_response(to_json(services->outcome.stats(query)));
		} catch (const std::out_of_range& error) {	//from が to より後
			throw ApiInputError(error.what());
		}
	});
}

}
