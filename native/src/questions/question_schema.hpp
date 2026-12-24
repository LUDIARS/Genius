// Domain: active-questioning
#pragma once
//質問の入力の検証 (src/questions/question-repository.ts の normalizeQuestion / normalizeTarget の移植)
//  文字列は JS の trim を通してから長さ (UTF-16 の単位) を見て、整えた値を返す。不正は domain::ValidationError
#include <string_view>

#include "questions/question_types.hpp"

namespace gn::questions {

QuestionTarget parse_question_target(const QuestionTarget& target);
//根拠が空・根拠が重なる・各欄が不正なら ValidationError。検査の順は Node 版と同じ (根拠 → 本文 → 文脈 → カテゴリ → 象限 → gap の種類)
GeneratedQuestion parse_generated_question(const GeneratedQuestion& input);
bool is_dedupe_target_kind(std::string_view kind);

}
