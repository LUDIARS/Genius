// Domain: distillation
#pragma once
//LLM の出力の検証で見つかった問題 (zod の issue に当たる)
//  json-completion は code と path だけを失敗の要約と訂正の指示に使う (値そのものは写さない)。
//  invalid_value (enum に無い値) は受け付ける値の一覧も持つ (訂正の指示に並べる)
#include <stdexcept>
#include <string>
#include <vector>

#include "json/value.hpp"

namespace gn::distill {

struct SchemaIssue {
	std::vector<std::string> path;	//"cards" "0" "category" のように (配列の位置も 10 進の文字列)
	std::string code;				//zod の code: invalid_type・invalid_value・too_small・too_big・unrecognized_keys・invalid_union など
	std::vector<json::Value> values;	//invalid_value のときの受け付ける値 (zod の issue.values)
};

//検証に通らなかった (zod の ZodError)。issues は zod と同じ順 (見つけた順) に並べる
class SchemaError : public std::runtime_error {
public:
	explicit SchemaError(std::vector<SchemaIssue> issues) : std::runtime_error("schema validation failed"), issues_(std::move(issues)) {}
	const std::vector<SchemaIssue>& issues() const { return issues_; }

private:
	std::vector<SchemaIssue> issues_;
};

}
