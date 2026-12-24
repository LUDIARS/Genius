// Domain: active-questioning
#include "services/question_queue_service.hpp"

#include <utility>

#include "pg/session.hpp"

namespace gn::services {

QuestionQueueService::QuestionQueueService(QuestionQueueServiceOptions options) : options_(std::move(options)) {}

std::vector<questions::QuestionQueueEntry> QuestionQueueService::list(const questions::ListQuestionsInput& input) {
	pg::Session session(options_.pool);
	return questions::PgQuestionQueueRepository(session, options_.queue).list(input);
}

std::optional<questions::QuestionQueueEntry> QuestionQueueService::get(const std::string& id) {
	pg::Session session(options_.pool);
	return questions::PgQuestionQueueRepository(session, options_.queue).get(id);
}

questions::AnswerQuestionResult QuestionQueueService::answer(const questions::AnswerQuestionInput& input) {
	pg::Session session(options_.pool);
	questions::PgQuestionQueueRepository queue(session, options_.queue);
	questions::QuestionAnswerService answers({ .cards = options_.cards, .llm = options_.llm, .queue = queue, .warning_sink = options_.warning_sink });
	return answers.answer(input);
}

questions::QuestionQueueEntry QuestionQueueService::dismiss(const std::string& id) {
	pg::Session session(options_.pool);
	questions::PgQuestionQueueRepository queue(session, options_.queue);
	questions::QuestionAnswerService answers({ .cards = options_.cards, .llm = options_.llm, .queue = queue, .warning_sink = options_.warning_sink });
	return answers.dismiss(id);
}

}
