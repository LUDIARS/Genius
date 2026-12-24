// Domain: http-api
//レビューの画面のための質問のキュー (spec/feature/active-questioning.md §3.1)
//  回答は loopback からしか来ないので answered_via は ui に決める (Discord の回答は別の経路で記録し、ここを通らない)
//@implements SPEC-GENIUS-ACTIVE-QUESTION-HTTP
#include <concepts>

#include "api/dto.hpp"
#include "api/routes/route_support.hpp"
#include "api/routes/routes.hpp"
#include "questions/question_errors.hpp"
#include "questions/question_types.hpp"

namespace gn::api {
namespace {

using json::Value;

constexpr std::int64_t MAX_QUESTION_LIST_LIMIT = 200;

//断った理由の文面はそのまま返す (画面が見せる)。閉じた質問・待ちの回答の置き換え・矛盾の勝ちカードの誤りは 409
template <std::invocable Handler>
ApiResponse question_scoped(Handler handler) {
	try {
		return handler();
	} catch (const questions::QuestionNotFoundError& error) {
		return error_response(error.what(), 404);
	} catch (const questions::QuestionNotOpenError& error) {
		return error_response(error.what(), 409);
	} catch (const questions::QuestionAnswerPendingError& error) {
		return error_response(error.what(), 409);
	} catch (const questions::ContradictionWinnerRequiredError& error) {
		return error_response(error.what(), 409);
	} catch (const questions::ContradictionWinnerMismatchError& error) {
		return error_response(error.what(), 409);
	}
}

}

void register_question_routes(ApiRouter& router, const SharedServices& services) {
	router.add("GET", "/api/clone/questions", [services](const ApiRequest& request) {
		InputReader reader;
		questions::ListQuestionsInput input;
		if (const Value* value = request.query.find("status")) input.status = reader.one_of(value, questions::QUESTION_STATUSES);
		const Page page = read_page(reader, request.query, MAX_QUESTION_LIST_LIMIT);
		input.limit = page.limit;
		input.offset = page.offset;
		reader.reject_unknown_keys(request.query, { "status", "limit", "offset" });
		reader.throw_if_failed();
		Value body = Value::object();
		body.set("questions", list_json(services->questions.list(input)));
		return json_response(body);
	});

	router.add("GET", "/api/clone/questions/:id", [services](const ApiRequest& request) {
		const std::optional<questions::QuestionQueueEntry> question = services->questions.get(request.param("id"));
		return question ? json_response(to_json(*question)) : error_response("Question not found", 404);
	});

	router.add("POST", "/api/clone/questions/:id/answer", [services](const ApiRequest& request) {
		const Value body = read_json(request);
		InputReader reader;
		questions::AnswerQuestionInput input{ .question_id = request.param("id"), .text = {}, .answered_via = "ui", .answered_by = {},
			.winner_card_id = {} };
		if (const Value* object = reader.object(body)) {
			input.text = reader.text(object->find("text"), questions::MAX_QUESTION_TEXT_LENGTH).value_or("");
			if (const Value* value = object->find("winnerCardId")) {
				input.winner_card_id = reader.text(value, questions::MAX_QUESTION_TARGET_ID_LENGTH);
			}
			reader.reject_unknown_keys(*object, { "text", "winnerCardId" });
		}
		reader.throw_if_failed();
		return question_scoped([&] { return json_response(to_json(services->questions.answer(input)), 201); });
	});

	router.add("POST", "/api/clone/questions/:id/dismiss", [services](const ApiRequest& request) {
		return question_scoped([&] { return json_response(to_json(services->questions.dismiss(request.param("id")))); });
	});
}

}
