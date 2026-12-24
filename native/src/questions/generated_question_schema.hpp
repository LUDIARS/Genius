// Domain: active-questioning
#pragma once
//質問を作る LLM が返す JSON の検証 (src/questions/question-generation-service.ts の generatedQuestionSchema)
//  zod の z.object(...).strict() と同じ issue を同じ順に出す (json-completion が訂正の指示に使う)。不正は SchemaError
#include "json/value.hpp"
#include "questions/question_types.hpp"

namespace gn::questions {

GeneratedQuestion parse_generated_question_output(const json::Value& value);

}
