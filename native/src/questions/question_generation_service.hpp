// Domain: active-questioning
#pragma once
//Q3 の gap の並び + Q4 の上限つきの質問の生成 (src/questions/question-generation-service.ts の移植、
//spec/feature/active-questioning.md §1・§2、W4b-2)
//  作った質問はカードと同じ public のゲートに必ず通し、sensitive → public の昇格は許さない
#include <cstdint>
#include <functional>
#include <vector>

#include "config/types.hpp"
#include "distill/distill_llm.hpp"
#include "distill/public_card_gate.hpp"
#include "log/warning_sink.hpp"
#include "questions/pg_gap_repository.hpp"
#include "questions/pg_question_repository.hpp"
#include "questions/question_types.hpp"

namespace gn::questions {

struct QuestionGenerationResult {
	std::vector<QuestionRecord> created;
	std::int64_t skipped = 0;
	std::int64_t open_count = 0;
};

//矛盾の検出 (ContradictionDetector::detect)。テストでは差し替える
using ContradictionSource = std::function<std::vector<GapEvidence>(std::int64_t limit)>;

struct QuestionGenerationServiceOptions {
	config::QuestionsConfig config;
	ContradictionSource contradictions;
	PgGapRepository& gaps;
	distill::DistillLlm& llm;
	distill::PublicCardGate& public_card_gate;
	PgQuestionRepository& questions;
	log::WarningSink warning_sink;	//空なら stderr
};

class QuestionGenerationService {
public:
	explicit QuestionGenerationService(QuestionGenerationServiceOptions options);

	//無効なら警告を出して何も作らない。open が上限なら何も作らない。走っている最中にもう一度呼ぶと std::logic_error。
	//1 つの検出の失敗・1 つの gap の生成の失敗はその分を飛ばして続ける (警告は種類だけで、根拠の中身を出さない)
	QuestionGenerationResult generate();

private:
	GeneratedQuestion generate_one(const GapEvidence& candidate);

	QuestionGenerationServiceOptions options_;
	bool running_ = false;
};

}
