// Domain: active-questioning
#pragma once
//Q8 — ingest の後の処理 (src/questions/ingest-question-hook.ts、spec/feature/active-questioning.md §5、
//SPEC-GENIUS-ACTIVE-QUESTION-INGEST)
//  completed と completed-with-errors のどちらでも走る (取りこぼしのある run でも、取り込めた分は穴が動いているので止めない)。
//  順は query_log の保持期間切れの削除 → 終わったセッションの質問の掃除 → 質問の生成 → Discord への送信と返信の取り込み →
//  「結果は?」の後日の配信。生成以外の失敗は警告に出すだけで、ほかを巻き込まない。生成が投げても送信と取り込みは回してから投げ直す
//  (届いている返信は、今回作れなかったこととは関係なく役に立つ)。口はどれも空 = 無効 (設定で明示)
#include <cstdint>
#include <functional>
#include <optional>

#include "ingest/ingest_ports.hpp"
#include "log/warning_sink.hpp"
#include "questions/ended_session_question_sweeper.hpp"
#include "questions/question_generation_service.hpp"

namespace gn::questions {

struct RelayRunCounts {
	std::int64_t asked = 0;
	std::int64_t answered = 0;
};

struct OutcomeFollowupCounts {
	std::int64_t asked = 0;
	std::int64_t recorded = 0;
};

struct OutcomeProposalCounts {
	std::int64_t proposed = 0;
	std::int64_t unknown = 0;
	std::int64_t failed = 0;
};

struct IngestQuestionHookOptions {
	std::function<QuestionGenerationResult()> generate;	//必須
	//空 = 終わったセッションの質問を外さない (Concordia を設定していない)。答えの見込みの無い質問で maxOpen が埋まるのを防ぐ
	std::function<QuestionSweepResult()> sweep_ended_sessions;
	//空 = query_log が無効。保持期間 (日) を過ぎた行を消して消した数を返す。retention_days が無ければ回さない
	std::function<std::int64_t(std::int64_t retention_days)> prune_query_log;
	std::optional<std::int64_t> retention_days;
	std::function<RelayRunCounts()> relay;	//空 = Discord の経路が無効 (Q6)
	std::function<OutcomeFollowupCounts()> outcome_followups;	//空 = 「結果は?」の後日の配信が無効 (judgment-outcome.md §3)
	log::WarningSink warning_sink;
	//空 = 行動ログからの案が無効 (outcome-lifelog.md §2)。「結果は?」の配信の直前に回し、できた案を配信に載せる
	std::function<OutcomeProposalCounts()> outcome_proposals{};
};

class IngestQuestionHook final : public ingest::IngestCompletionHook {
public:
	//generate が空なら std::invalid_argument
	explicit IngestQuestionHook(IngestQuestionHookOptions options);

	ingest::IngestRunQuestions on_run_completed(std::string_view status, ingest::IngestRunFollower* follower) override;

private:
	//どれも、口が無ければ 0 件、失敗なら警告に出して空
	std::optional<std::int64_t> prune_query_log();
	std::optional<std::int64_t> sweep_ended_sessions();
	std::optional<RelayRunCounts> relay_to_discord();
	std::optional<OutcomeProposalCounts> run_outcome_proposals();
	std::optional<OutcomeFollowupCounts> run_outcome_followups();
	void housekeeping(ingest::IngestRunFollower& follower);
	QuestionGenerationResult questions(ingest::IngestRunFollower& follower);
	void outcomes(ingest::IngestRunFollower& follower);

	IngestQuestionHookOptions options_;
};

}
