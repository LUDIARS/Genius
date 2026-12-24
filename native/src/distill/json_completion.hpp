// Domain: distillation
#pragma once
//LLM に JSON を出させて検証する (src/distill/json-completion.ts の移植)
//  出力から JSON の候補を取り出し (全体・最初の ```json の囲み・最初の { / [ から括弧の対が閉じるまで)、最初に読めたものを
//  検証する。失敗したら 2 回まで頼み直す。スキーマの違反は「何が違ったか」の指示を system prompt に付けて頼み直す。
//  3 回とも失敗したら DistillationOutputError。文面には LLM の出力を写さない
#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "distill/distill_errors.hpp"
#include "distill/distill_llm.hpp"
#include "distill/schema_issue.hpp"
#include "json/value.hpp"

namespace gn::distill {

inline constexpr int JSON_COMPLETION_MAX_RETRIES = 2;

namespace detail {

//JSON.parse と同じ文法で最初に読めた候補。どれも読めなければ最後の候補の SyntaxError の要約を返す
std::variant<json::Value, std::string> parse_first_candidate(const std::string& raw);
//"ZodError(cards.0.id: invalid_type, …)"
std::string summarize_schema_error(const SchemaError& error);
//訂正の指示。指示にできる問題が無ければ std::nullopt
std::optional<std::string> correction_hint(const SchemaError& error);
DistillCompletionRequest with_correction_hint(const DistillCompletionRequest& request, const std::string& hint);
[[noreturn]] void throw_output_error(const std::vector<std::string>& failures);

}

//validate は読めた JSON を T にする。合わなければ SchemaError を投げる
template <class T>
T request_validated_json(DistillLlm& llm, const DistillCompletionRequest& request, const std::function<T(const json::Value&)>& validate) {
	std::vector<std::string> failures;
	//直前の試行への訂正の指示だけを載せる。構文の失敗にはスキーマから作れる指示が無いので空に戻し、
	//関係の無くなった前回の指示を引きずらない
	std::optional<std::string> hint;
	for (int attempt = 0; attempt <= JSON_COMPLETION_MAX_RETRIES; ++attempt) {
		//三項演算子だと訂正の指示が無い回も request を一時オブジェクトへ写してしまう (GCC 15 -O3 はその写しを
		//maybe-uninitialized と誤検知する) ので、指示がある回だけ作る
		const std::string raw = hint ? llm.complete(detail::with_correction_hint(request, *hint)) : llm.complete(request);
		auto parsed = detail::parse_first_candidate(raw);
		if (auto* syntax = std::get_if<std::string>(&parsed)) {
			failures.push_back(*syntax);
			hint.reset();
			continue;
		}
		try {
			return validate(std::get<json::Value>(parsed));
		} catch (const SchemaError& error) {
			failures.push_back(detail::summarize_schema_error(error));
			hint = detail::correction_hint(error);
		}
	}
	detail::throw_output_error(failures);
}

}
