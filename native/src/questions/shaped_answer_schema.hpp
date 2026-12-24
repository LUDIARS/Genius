// Domain: active-questioning
#pragma once
//回答をカードの形に整える LLM が返す JSON の検証 (src/questions/question-answer-service.ts の shapedAnswerSchema)
//  { situation, judgment, rationale, tags? } の strict。tags は省略なら []。不正は SchemaError
#include <string>
#include <vector>

#include "json/value.hpp"

namespace gn::questions {

struct ShapedAnswer {
	std::string situation;
	std::string judgment;
	std::string rationale;
	std::vector<std::string> tags;
};

ShapedAnswer parse_shaped_answer(const json::Value& value);

}
