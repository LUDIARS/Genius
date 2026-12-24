// Domain: active-questioning
#pragma once
//質問のキューの service (src/services/question-queue-service.ts の移植、W4b-4)
//  読みは repository、カードを書くものは必ず QuestionAnswerService を通す (整理の規則 (§4) を HTTP 以外の経路でも守る)。
//  呼び出しごとに pool から接続を借りる。answer は LLM が整える間も 1 本持ったままなので、同時に回す数は pool の上限より少なくする
//@implements SPEC-GENIUS-ACTIVE-QUESTION-QUEUE
#include <optional>
#include <string>
#include <vector>

#include <portus/db.hpp>

#include "distill/distill_llm.hpp"
#include "log/warning_sink.hpp"
#include "questions/pg_question_queue_repository.hpp"
#include "questions/question_answer_service.hpp"
#include "questions/question_card_port.hpp"

namespace gn::services {

struct QuestionQueueServiceOptions {
	portus::DbPool& pool;
	questions::QuestionCardPort& cards;	//実体は CardService
	distill::DistillLlm& llm;
	log::WarningSink warning_sink{};	//空なら stderr
	questions::PgQuestionQueueRepositoryOptions queue{};
};

class QuestionQueueService {
public:
	explicit QuestionQueueService(QuestionQueueServiceOptions options);

	std::vector<questions::QuestionQueueEntry> list(const questions::ListQuestionsInput& input);
	std::optional<questions::QuestionQueueEntry> get(const std::string& id);
	//失敗の型は QuestionAnswerService::answer / dismiss と同じ
	questions::AnswerQuestionResult answer(const questions::AnswerQuestionInput& input);
	questions::QuestionQueueEntry dismiss(const std::string& id);

private:
	QuestionQueueServiceOptions options_;
};

}
