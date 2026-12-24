// Domain: http-api
//席の提案と人間の確定 (spec/feature/judgment-outcome.md §4)
//@implements SPEC-GENIUS-SEAT-TAG
#include <algorithm>

#include "api/dto.hpp"
#include "api/routes/route_support.hpp"
#include "api/routes/routes.hpp"
#include "seats/seat_decision_conflict_error.hpp"

namespace gn::api {
namespace {

using json::Value;

constexpr std::int64_t MAX_SEAT_PROPOSAL_LIST_LIMIT = 500;
//1 回の要求で判定の backend を呼ぶ回数の上限。大量の backfill は CLI で回す
constexpr std::int64_t MAX_GENERATE_LIMIT = 50;
constexpr std::int64_t DEFAULT_GENERATE_LIMIT = 20;

domain::SeatDecision read_decision(const Value& body) {
	InputReader reader;
	domain::SeatDecision decision;
	if (const Value* object = reader.object(body)) {
		const Value* action = object->find("action");
		const bool confirm = action != nullptr && action->is_string() && action->as_string() == "confirm";
		const bool reject = action != nullptr && action->is_string() && action->as_string() == "reject";
		if (!confirm && !reject) {
			reader.fail("Invalid discriminator value. Expected 'confirm' | 'reject'");
		} else {
			decision.action = action->as_string();
			//省略 = 提案どおり、null = 席なし、席 = その席
			if (const Value* seat = confirm ? object->find("seat") : nullptr) {
				decision.seat.emplace(seat->is_null() ? std::nullopt : reader.one_of(seat, domain::JUDGMENT_SEATS));
			}
			decision.decided_by = reader.text(object->find("decidedBy"), domain::MAX_DECISION_AUTHOR_LENGTH).value_or("");
			if (confirm) reader.reject_unknown_keys(*object, { "action", "seat", "decidedBy" });
			else reader.reject_unknown_keys(*object, { "action", "decidedBy" });
		}
	}
	reader.throw_if_failed();
	return decision;
}

}

void register_seat_routes(ApiRouter& router, const SharedServices& services) {
	router.add("GET", "/api/clone/seat-proposals", [services](const ApiRequest& request) {
		InputReader reader;
		std::optional<std::string> status;
		if (const Value* value = request.query.find("status")) status = reader.one_of(value, domain::SEAT_PROPOSAL_STATUSES);
		const Page page = read_page(reader, request.query, MAX_SEAT_PROPOSAL_LIST_LIMIT);
		reader.reject_unknown_keys(request.query, { "status", "limit", "offset" });
		reader.throw_if_failed();
		Value body = Value::object();
		body.set("proposals", list_json(services->seats.list(status, page.limit, page.offset)));
		body.set("coverage", to_json(services->seats.coverage()));
		return json_response(body);
	});

	router.add("POST", "/api/clone/seat-proposals/generate", [services](const ApiRequest& request) {
		const Value body = read_json(request);
		InputReader reader;
		std::int64_t limit = DEFAULT_GENERATE_LIMIT;
		if (const Value* object = reader.object(body)) {
			if (const Value* value = object->find("limit")) limit = reader.integer(value, { .min = 1, .max = MAX_GENERATE_LIMIT }).value_or(0);
			reader.reject_unknown_keys(*object, { "limit" });
		}
		reader.throw_if_failed();
		const seats::GenerateSeatProposalsResult result = services->seats.generate(limit);
		Value out = Value::object();
		out.set("scanned", to_json(result.scanned));
		out.set("proposed", to_json(result.proposed));
		out.set("failed", to_json(result.failed));
		return json_response(out);
	});

	router.add("POST", "/api/clone/seat-proposals/:id/decision", [services](const ApiRequest& request) {
		const domain::SeatDecision decision = read_decision(read_json(request));
		return card_scoped([&] {
			try {
				return json_response(to_json(services->seats.decide(request.param("id"), decision)));
			} catch (const seats::SeatDecisionConflictError& error) {
				return error_response(error.what(), 409);
			}
		});
	});
}

}
