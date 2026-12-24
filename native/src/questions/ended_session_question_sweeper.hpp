// Domain: session-discard
#pragma once
//元のセッションが終わっていて答えの見込みが無い open の質問を discarded にし、questions.maxOpen の枠を空ける
//(src/questions/ended-session-question-sweeper.ts、operations.md §14、SPEC-GENIUS-ENDED-SESSION-DISCARD)
//  質問の元のセッション = 根拠のカード (card / card-context / card-pair) の出典の transcript の Concordia のセッション。
//  外すのは次の全部を満たす質問だけ:
//  - カードの根拠を 1 つ以上持つ (query_log / category だけの質問はセッション由来でない)
//  - 根拠のカードのどれでも元のセッションを特定でき、Concordia が終端の状態と答えた (1 枚でも不明なら残す)
//  - 答えの行が無い (discard の条件付きの UPDATE が保証する)
//  DB への口は関数で受ける (呼び出しごとに pool から接続を借りられるように)
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "domain/card.hpp"
#include "log/warning_sink.hpp"
#include "questions/question_types.hpp"
#include "sessions/session_status.hpp"
#include "sessions/transcript_session_origins.hpp"

namespace gn::questions {

struct EndedSessionQuestionSweeperOptions {
	std::function<std::vector<QuestionQueueEntry>(std::int64_t limit, std::int64_t offset)> list_open;	//status = open の一覧
	std::function<bool(const std::string& id, const std::string& reason)> discard;	//外せたら true
	std::function<std::optional<domain::CloneCard>(const std::string& id)> card_by_id;
	sessions::SessionOriginResolver& origins;
	sessions::SessionStatusLookup& sessions;
	log::WarningSink warning_sink;
};

struct QuestionSweepResult {
	std::int64_t discarded = 0;
	std::int64_t unconfirmed = 0;	//元のセッションを特定できない・終わりを確かめられなかったので残した数

	bool operator==(const QuestionSweepResult&) const = default;
};

class EndedSessionQuestionSweeper {
public:
	//口のどれかが空なら std::invalid_argument
	explicit EndedSessionQuestionSweeper(EndedSessionQuestionSweeperOptions options);

	QuestionSweepResult sweep();

private:
	EndedSessionQuestionSweeperOptions options_;
};

}
