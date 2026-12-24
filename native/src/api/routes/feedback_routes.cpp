// Domain: http-api
//@implements SPEC-GENIUS-CARD-FEEDBACK-HTTP
#include "api/dto.hpp"
#include "api/routes/route_support.hpp"
#include "api/routes/routes.hpp"
#include "domain/feedback.hpp"
#include "feedback/card_feedback_not_allowed_error.hpp"

namespace gn::api {
namespace {

using json::Value;

constexpr std::int64_t MAX_RECENT_FEEDBACK = 50;
constexpr std::size_t MAX_ID_LENGTH = 64;

struct FeedbackRequest {
	domain::RecordCardFeedbackInput input;
	bool public_only = false;
};

FeedbackRequest read_feedback(const Value& body) {
	InputReader reader;
	FeedbackRequest request;
	if (const Value* object = reader.object(body)) {
		//本文の cardId は公開の入力の形を保つためだけに受ける。使うのは経路の id
		if (const Value* value = object->find("cardId")) reader.text(value, MAX_ID_LENGTH);
		//知らない評価は既定値へ倒さず 400 (送ったのに効いていない、を起こさない)
		request.input.rating = reader.one_of(object->find("rating"), domain::CARD_FEEDBACK_RATINGS).value_or("");
		if (const Value* value = object->find("queryId")) request.input.query_id = reader.text(value, MAX_ID_LENGTH);
		if (const Value* value = object->find("source")) request.input.source = reader.text(value, domain::MAX_FEEDBACK_SOURCE_LENGTH);
		if (const Value* value = object->find("note")) request.input.note = reader.text(value, domain::MAX_FEEDBACK_NOTE_LENGTH);
		//public のカードしか見せていない経路 (MCP) が立てる。制限を強める向きにだけ働くので、true しか受けない
		if (const Value* value = object->find("publicOnly")) {
			request.public_only = value->is_bool() && value->as_bool();
			if (!request.public_only) reader.fail("Invalid input: expected true");
		}
		reader.reject_unknown_keys(*object, { "cardId", "rating", "queryId", "source", "note", "publicOnly" });
	}
	reader.throw_if_failed();
	return request;
}

}

void register_feedback_routes(ApiRouter& router, const SharedServices& services) {
	router.add("POST", "/api/clone/cards/:id/feedback", [services](const ApiRequest& request) {
		const FeedbackRequest input = read_feedback(read_json(request));
		return card_scoped([&] {
			try {
				const feedback::RecordFeedbackResult result = services->feedback.record(request.param("id"), input.input, input.public_only);
				Value body = Value::object();
				body.set("summary", to_json(result.summary));
				body.set("archived", result.archived);
				body.set("id", result.entry.id);
				return json_response(body, 201);
			} catch (const feedback::CardFeedbackNotAllowedError&) {
				return error_response("Card is not available", 403);
			}
		});
	});

	//note (自由文) を含むので、loopback と許可した origin の中だけに置き、公開の書き出しには出さない (spec/feature/card-feedback.md §3)
	router.add("GET", "/api/clone/cards/:id/feedback", [services](const ApiRequest& request) {
		return card_scoped([&] {
			const CardFeedbackView view = services->feedback.view(request.param("id"), MAX_RECENT_FEEDBACK);
			Value body = Value::object();
			body.set("summary", to_json(view.summary));
			body.set("recent", list_json(view.recent));
			body.set("archivedByFeedback", view.archived_by_feedback);
			return json_response(body);
		});
	});
}

}
