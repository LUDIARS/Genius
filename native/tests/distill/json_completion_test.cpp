// Domain: distillation
//test/distill/json-completion.test.ts の移植
//  zod のスキーマの代わりに、同じ形を検べて zod と同じ issue (path と code、enum なら受け付ける値) を出す小さな検証を書く
#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "check.hpp"
#include "distill/json_completion.hpp"
#include "json/stringify.hpp"
#include "distill/test_schemas.hpp"

namespace {

using gn::distill::DistillationOutputError;
using gn::distill::DistillCompletionRequest;
using gn::distill::DistillLlm;
using gn::test::category_schema;
using gn::test::id_schema;
using gn::json::Value;

DistillCompletionRequest base_request() {
	DistillCompletionRequest value;
	value.purpose = gn::distill::DistillPurpose::cards;
	value.system_prompt = "Return JSON only.";
	value.prompt = std::string("synthetic input");
	return value;
}

//出力を順に返し、使い切ったら最後のものを返し続ける。system prompt を覚える
class ScriptedLlm : public DistillLlm {
public:
	explicit ScriptedLlm(std::vector<std::string> outputs) : outputs_(std::move(outputs)) {}
	void assert_ready() override {}
	std::string complete(const DistillCompletionRequest& request) override {
		prompts.push_back(request.system_prompt);
		const std::size_t index = std::min(index_++, outputs_.size() - 1);
		return outputs_[index];
	}
	std::vector<std::string> prompts;

private:
	std::vector<std::string> outputs_;
	std::size_t index_ = 0;
};

std::string run_ids(ScriptedLlm& llm) {
	return gn::json::stringify(gn::distill::request_validated_json<Value>(llm, base_request(), id_schema));
}

std::string error_of(const std::function<void()>& call) {
	try {
		call();
	} catch (const DistillationOutputError& error) {
		return error.what();
	}
	throw gn::test::Failure("expected DistillationOutputError");
}

std::size_t count(const std::string& text, const std::string& needle) {
	std::size_t found = 0;
	for (auto at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) ++found;
	return found;
}

}

GN_TEST("parses bare JSON output") {
	ScriptedLlm llm({ R"({"cards":[]})" });
	GN_CHECK_EQ(run_ids(llm), std::string(R"({"cards":[]})"));
}

GN_TEST("parses a fenced JSON block") {
	ScriptedLlm llm({ "```json\n{\"cards\":[{\"id\":\"a\"}]}\n```" });
	GN_CHECK_EQ(run_ids(llm), std::string(R"({"cards":[{"id":"a"}]})"));
}

GN_TEST("parses a fenced JSON block followed by commentary (2026-07-31 の 482 件失敗の実出力形)") {
	ScriptedLlm llm({ "```json\n{\"cards\": []}\n```\n\nThis document is a status log with no counterfactual decisions." });
	GN_CHECK_EQ(run_ids(llm), std::string(R"({"cards":[]})"));
}

GN_TEST("parses JSON preceded and followed by prose without a fence") {
	ScriptedLlm llm({ "Here is the result:\n{\"cards\":[{\"id\":\"b\"}]}\nLet me know if anything else." });
	GN_CHECK_EQ(run_ids(llm), std::string(R"({"cards":[{"id":"b"}]})"));
}

GN_TEST("parses JSON even when the commentary contains brackets before it") {
	//解説文の `[` を JSON の開始と誤認しない (`{` 起点も独立に試す)
	ScriptedLlm llm({ "Result [see notes below]:\n{\"cards\":[{\"id\":\"c\"}]}\nDone." });
	GN_CHECK_EQ(run_ids(llm), std::string(R"({"cards":[{"id":"c"}]})"));
}

GN_TEST("parses JSON even when the commentary after it contains braces") {
	//「最後の `}`」で切ると後続解説文まで巻き込むので、括弧の対応で切り出す
	ScriptedLlm llm({ "{\"cards\":[{\"id\":\"d\"}]}\n\nUse {} when the document has no decision." });
	GN_CHECK_EQ(run_ids(llm), std::string(R"({"cards":[{"id":"d"}]})"));
}

GN_TEST("does not stop at a brace inside a JSON string literal") {
	ScriptedLlm llm({ "Result:\n{\"cards\":[{\"id\":\"} not the end \\\" either\"}]}\nDone." });
	GN_CHECK_EQ(run_ids(llm), std::string(R"({"cards":[{"id":"} not the end \" either"}]})"));
}

GN_TEST("fails with a bounded summary that never transcribes the LLM output") {
	ScriptedLlm llm({ "not json at all SECRET-LLM-OUTPUT" });
	const std::string message = error_of([&] { run_ids(llm); });
	GN_CHECK(message.find("after 3 attempts") != std::string::npos);
	GN_CHECK(message.find("SyntaxError") != std::string::npos);
	GN_CHECK(message.find("SECRET-LLM-OUTPUT") == std::string::npos);
}

GN_TEST("summarizes schema violations as Zod issue codes and paths only") {
	ScriptedLlm llm({ R"({"cards":[{"id":123,"leak":"SECRET-CARD-VALUE"}]})" });
	const std::string message = error_of([&] { run_ids(llm); });
	GN_CHECK(message.find("ZodError") != std::string::npos);
	GN_CHECK(message.find("cards.0.id") != std::string::npos);
	GN_CHECK(message.find("SECRET-CARD-VALUE") == std::string::npos);
}

GN_TEST("feeds the invalid-enum-value list back into the retry prompt so the model can self-correct") {
	ScriptedLlm llm({ R"({"cards":[{"category":"quality"}]})", R"({"cards":[{"category":"review"}]})" });
	const auto result = gn::distill::request_validated_json<Value>(llm, base_request(), category_schema({ "impl-design", "review", "general" }));
	GN_CHECK_EQ(gn::json::stringify(result), std::string(R"({"cards":[{"category":"review"}]})"));
	GN_CHECK_EQ(llm.prompts.size(), std::size_t{ 2 });
	GN_CHECK_EQ(llm.prompts[0], base_request().system_prompt);
	GN_CHECK(llm.prompts[1].find("did not satisfy the required schema") != std::string::npos);
	GN_CHECK(llm.prompts[1].find("impl-design") != std::string::npos);
	GN_CHECK(llm.prompts[1].find("review") != std::string::npos);
	GN_CHECK(llm.prompts[1].find("general") != std::string::npos);
}

GN_TEST("retries with the same prompt on a JSON syntax failure (no correction hint available)") {
	ScriptedLlm llm({ "not json at all", R"({"cards":[{"id":"a"}]})" });
	GN_CHECK_EQ(run_ids(llm), std::string(R"({"cards":[{"id":"a"}]})"));
	GN_CHECK(llm.prompts == (std::vector<std::string>{ base_request().system_prompt, base_request().system_prompt }));
}

GN_TEST("states the allowed-value list once when every array element repeats the same enum violation") {
	ScriptedLlm llm({ R"({"cards":[{"category":"quality"},{"category":"security"},{"category":"perf"}]})", R"({"cards":[{"category":"review"}]})" });
	gn::distill::request_validated_json<Value>(llm, base_request(), category_schema({ "impl-design", "review" }));
	//3 要素すべてが同じ違反でも、受理値一覧の反復は 1 回だけ
	const std::string& retry = llm.prompts.at(1);
	GN_CHECK_EQ(count(retry, "must be exactly one of"), std::size_t{ 1 });
	GN_CHECK(retry.find("cards[].category") != std::string::npos);
	GN_CHECK(retry.find("cards.0.category") == std::string::npos);
}

GN_TEST("drops a stale schema hint when the following attempt fails to parse as JSON") {
	ScriptedLlm llm({ R"({"cards":[{"category":"quality"}]})", "not json at all", R"({"cards":[{"category":"review"}]})" });
	const auto result = gn::distill::request_validated_json<Value>(llm, base_request(), category_schema({ "impl-design", "review" }));
	GN_CHECK_EQ(gn::json::stringify(result), std::string(R"({"cards":[{"category":"review"}]})"));
	GN_CHECK(llm.prompts.at(1).find("must be exactly one of") != std::string::npos);
	GN_CHECK_EQ(llm.prompts.at(2), base_request().system_prompt);
}

GN_TEST("never compounds correction hints across attempts") {
	ScriptedLlm llm({ R"({"cards":[{"category":"quality"}]})" });
	try {
		gn::distill::request_validated_json<Value>(llm, base_request(), category_schema({ "impl-design", "review" }));
	} catch (const DistillationOutputError&) {
	}
	GN_CHECK_EQ(llm.prompts.size(), std::size_t{ 3 });
	for (std::size_t i = 1; i < llm.prompts.size(); ++i) {
		GN_CHECK_EQ(count(llm.prompts[i], "did not satisfy the required schema"), std::size_t{ 1 });
		GN_CHECK(llm.prompts[i].starts_with(base_request().system_prompt));
	}
}

//--- C++ 版で足したもの ---

GN_TEST("writes the same failure summary and hint text as the Node build") {
	ScriptedLlm llm({ "{\"cards\":[}", "x", R"({"cards":[{"category":"q"},{"category":1},{"category":"r"},{"category":"s"},{"category":"t"},{"category":"u"}]})" });
	const std::string message = error_of([&] { gn::distill::request_validated_json<Value>(llm, base_request(), category_schema({ "a", "b" })); });
	GN_CHECK_EQ(message, std::string("Distillation returned invalid JSON after 3 attempts: SyntaxError | SyntaxError | ZodError(cards.0.category: invalid_value, "
		"cards.1.category: invalid_value, cards.2.category: invalid_value, cards.3.category: invalid_value, cards.4.category: invalid_value, …)"));
	ScriptedLlm hinted({ R"({"cards":[{"category":"q"}]})", R"({"cards":[{"category":"a"}]})" });
	gn::distill::request_validated_json<Value>(hinted, base_request(), category_schema({ "a", "b" }));
	GN_CHECK_EQ(hinted.prompts.at(1), std::string("Return JSON only.\n\nYour previous reply did not satisfy the required schema: "
		"Every cards[].category must be exactly one of: \"a\", \"b\". Do not invent a value outside this list. "
		"Reply again with the full corrected JSON, following the rules above."));
}

GN_TEST("reports the V8 position of the last candidate's SyntaxError") {
	//候補は trim した全体・{ から閉じるまで・[ から閉じるまで。要約に残るのは最後の候補 "[1 2]" の位置 (Node 版も同じ)
	ScriptedLlm llm({ "  {\"cards\": [1 2]}  " });
	const std::string message = error_of([&] { run_ids(llm); });
	GN_CHECK(message.ends_with("SyntaxError(position 3) | SyntaxError(position 3) | SyntaxError(position 3)"));
	ScriptedLlm fenced({ "```JSON\n{\"cards\":[{\"id\":\"e\"}]}\n```" });
	GN_CHECK_EQ(run_ids(fenced), std::string(R"({"cards":[{"id":"e"}]})"));
}

GN_TEST_MAIN()
