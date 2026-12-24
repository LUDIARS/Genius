// Domain: active-questioning
#pragma once
//質問のキューの失敗の型 (src/questions/question-repository.ts・question-queue-repository.ts・question-answer-service.ts の移植)
//  どれも黙って飛ばさずに型で分けて返す。HTTP の写し方 (404 / 409 / 400) は W5
#include <optional>
#include <stdexcept>
#include <string>

#include "questions/question_types.hpp"

namespace gn::questions {

//open の質問が上限に達している
class QuestionCapacityError : public std::runtime_error {
public:
	explicit QuestionCapacityError(std::int64_t max_open)
		: std::runtime_error("Question queue already reached maxOpen=" + std::to_string(max_open)) {}
};

//その対象はもう訊いた (run をまたいだ重複の排除)
class QuestionTargetAlreadyAskedError : public std::runtime_error {
public:
	explicit QuestionTargetAlreadyAskedError(const QuestionTarget& target)
		: std::runtime_error("Question target was already asked: " + target.kind + ":" + target.id) {}
};

class QuestionNotFoundError : public std::runtime_error {
public:
	explicit QuestionNotFoundError(const std::string& id) : std::runtime_error("Question not found: " + id) {}
};

//open でなくなった質問への遷移。二度目の回答・却下を黙って無視しない
class QuestionNotOpenError : public std::runtime_error {
public:
	QuestionNotOpenError(const std::string& id, const std::string& status) : std::runtime_error("Question " + id + " is " + status + ", not open") {}

protected:
	explicit QuestionNotOpenError(const std::string& message, int) : std::runtime_error(message) {}
};

//discard 済みの質問への回答 (spec/feature/operations.md §14)。後から届いた回答は取り込まない
class QuestionDiscardedError : public QuestionNotOpenError {
public:
	QuestionDiscardedError(const std::string& id, const std::optional<std::string>& reason)
		: QuestionNotOpenError("Question " + id + " was discarded (" + reason.value_or("unknown reason") + "); late answers are not ingested", 0) {}
};

//保存した回答がまだカードになっていない。同じ文面なら繰り返してよいが、別の文面で置き換えない (§4)
class QuestionAnswerPendingError : public std::runtime_error {
public:
	explicit QuestionAnswerPendingError(const std::string& id) : std::runtime_error("Question " + id + " already has a saved answer waiting for card creation") {}
};

//矛盾の質問の勝ちカードが対の 2 枚のどちらでもない
class ContradictionWinnerMismatchError : public std::runtime_error {
public:
	ContradictionWinnerMismatchError(const std::string& question_id, const std::string& winner_card_id)
		: std::runtime_error("Card " + winner_card_id + " is not part of the contradiction pair of question " + question_id) {}
};

class ContradictionWinnerRequiredError : public std::runtime_error {
public:
	explicit ContradictionWinnerRequiredError(const std::string& question_id)
		: std::runtime_error("Question " + question_id + " is a contradiction and needs winnerCardId") {}
};

}
