// Domain: http-api
//行動ログからの案の照会と確定 (spec/feature/outcome-lifelog.md §6・§7。Node 版には無い)
//  通知先を選ばない API。外へ転送してよいのは evidenceSummary・verdict・confidence だけ
//@implements SPEC-GENIUS-OUTCOME-LIFELOG
#include "api/dto.hpp"
#include "api/routes/route_support.hpp"
#include "api/routes/routes.hpp"
#include "outcome/outcome_proposal_error.hpp"

namespace gn::api {
namespace {

using json::Value;

constexpr std::int64_t MAX_PROPOSAL_LIST_LIMIT = 500;

domain::OutcomeProposalDecision read_decision(const Value& body) {
	InputReader reader;
	domain::OutcomeProposalDecision decision;
	if (const Value* object = reader.object(body)) {
		decision.action = reader.one_of(object->find("action"), domain::OUTCOME_PROPOSAL_ACTIONS).value_or("");
		decision.by = reader.text(object->find("by"), domain::MAX_OUTCOME_DECIDER_LENGTH).value_or("");
		//確定した経路の名前。語彙の外は 400 (黙って api に丸めない)
		decision.via = reader.one_of(object->find("via"), domain::OUTCOME_RECORDED_VIA).value_or("");
		if (decision.action == "correct") {
			decision.verdict = reader.one_of(object->find("verdict"), domain::OUTCOME_VERDICTS);
			decision.adopted_decision = reader.text(object->find("adoptedDecision"), domain::MAX_OUTCOME_TEXT_LENGTH);
			decision.actual_result = reader.text(object->find("actualResult"), domain::MAX_OUTCOME_TEXT_LENGTH);
			reader.reject_unknown_keys(*object, { "action", "by", "via", "verdict", "adoptedDecision", "actualResult" });
		} else {
			reader.reject_unknown_keys(*object, { "action", "by", "via" });
		}
	}
	reader.throw_if_failed();
	return decision;
}

}

void register_outcome_proposal_routes(ApiRouter& router, const SharedServices& services) {
	router.add("GET", "/api/clone/outcome-proposals", [services](const ApiRequest& request) {
		InputReader reader;
		std::optional<std::string> status;
		if (const Value* value = request.query.find("status")) status = reader.one_of(value, domain::OUTCOME_PROPOSAL_STATUSES);
		const Page page = read_page(reader, request.query, MAX_PROPOSAL_LIST_LIMIT);
		reader.reject_unknown_keys(request.query, { "status", "limit", "offset" });
		reader.throw_if_failed();
		Value body = Value::object();
		body.set("proposals", list_json(services->outcome_proposals.list(status, page.limit, page.offset)));
		return json_response(body);
	});

	router.add("POST", "/api/clone/outcome-proposals/:cardId/decision", [services](const ApiRequest& request) {
		const domain::OutcomeProposalDecision decision = read_decision(read_json(request));
		return card_scoped([&] {
			try {
				const outcome::OutcomeProposalDecisionResult result = services->outcome_proposals.decide(request.param("cardId"), decision);
				Value body = Value::object();
				body.set("proposal", to_json(result.proposal));
				body.set("outcome", result.outcome ? to_json(*result.outcome) : Value());
				return json_response(body);
			} catch (const outcome::OutcomeProposalConflictError& error) {
				return error_response(error.what(), 409);
			}
		});
	});

	router.add("GET", "/api/clone/stats/outcome-proposals", [services](const ApiRequest&) {
		return json_response(to_json(services->outcome_proposals.stats()));
	});
}

}
