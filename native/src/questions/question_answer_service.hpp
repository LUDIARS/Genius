// Domain: active-questioning
#pragma once
//Q7: 回答を判断のカードにし、質問が始めた整理を終える (src/questions/question-answer-service.ts の移植、
//spec/feature/active-questioning.md §4、W4b-2)
//  回答者の言葉を先に保存し、その場で書き換えない。整えたカードは派生物なので、意味が変わっても question_answers.text まで辿れる
#include <optional>
#include <string>

#include "distill/distill_llm.hpp"
#include "log/warning_sink.hpp"
#include "questions/pg_question_queue_repository.hpp"
#include "questions/question_card_port.hpp"
#include "questions/question_types.hpp"

namespace gn::questions {

struct AnswerQuestionInput {
	std::string question_id;
	std::string text;
	std::string answered_via;
	//誰の判断か (Discord の user id など)。作るカードの decided_by になる。同定できない経路 (WebUI) は省略し、判断者不明のまま残す
	std::optional<std::string> answered_by;
	//矛盾の対の勝ちカード。もう 1 枚はこの回答から作るカードに置き換えられる (§3.1)
	std::optional<std::string> winner_card_id;
};

struct AnswerQuestionResult {
	QuestionQueueEntry question;
	QuestionAnswerRecord answer;
	domain::CloneCard card;
	std::optional<std::string> superseded_card_id;	//置き換えた対の負けカード・退役した整理の対象
};

struct QuestionAnswerServiceOptions {
	QuestionCardPort& cards;
	distill::DistillLlm& llm;
	PgQuestionQueueRepository& queue;
	log::WarningSink warning_sink;	//空なら stderr
};

//@implements SPEC-GENIUS-ACTIVE-QUESTION-ANSWER
class QuestionAnswerService {
public:
	explicit QuestionAnswerService(QuestionAnswerServiceOptions options);

	//無い質問は QuestionNotFoundError、discard 済みは QuestionDiscardedError (警告も出す)。
	//矛盾の質問で勝ちカードが無ければ ContradictionWinnerRequiredError、対の外なら ContradictionWinnerMismatchError (どれも何も書かない)。
	//整える・カードを作る・置き換えるのどこで失敗しても、保存した回答は open の質問に残り、同じ文面でやり直せる
	AnswerQuestionResult answer(const AnswerQuestionInput& input);
	QuestionQueueEntry dismiss(const std::string& question_id);

private:
	std::optional<std::string> resolve_supersede_target(const QuestionQueueEntry& question, const std::optional<std::string>& contradiction_loser);
	std::string supersede(const std::string& target_card_id, const std::string& replacement_id, const std::string& answered_via);

	QuestionAnswerServiceOptions options_;
};

}
