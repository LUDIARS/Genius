// Domain: distillation
//json-completion の Node 版との互換 (spec/plan/cpp-port.md の W3)
//native/tests/tools/json-completion-compat.ts が LLM の出力の並びごとに Node 版の結果 (取り出せた値・失敗の文面・頼み直しの
//system prompt) を書き出す。C++ 版が同じ出力の並びで同じ結果を出すかを比べる。パスは ctest の fixture が GN_JSON_COMPLETION_COMPAT_JSON で渡す
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "distill/json_completion.hpp"
#include "distill/test_schemas.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"

namespace {

using gn::json::Value;

class ScriptedLlm : public gn::distill::DistillLlm {
public:
	explicit ScriptedLlm(std::vector<std::string> outputs) : outputs_(std::move(outputs)) {}
	void assert_ready() override {}
	std::string complete(const gn::distill::DistillCompletionRequest& request) override {
		prompts.push_back(Value(request.system_prompt));
		return outputs_[std::min(index_++, outputs_.size() - 1)];
	}
	Value::Array prompts;

private:
	std::vector<std::string> outputs_;
	std::size_t index_ = 0;
};

Value expectations() {
	const char* path = std::getenv("GN_JSON_COMPLETION_COMPAT_JSON");
	if (path == nullptr || *path == '\0') throw gn::test::Failure("GN_JSON_COMPLETION_COMPAT_JSON is not set (run this through ctest)");
	std::ifstream file(path, std::ios::binary);
	std::ostringstream text;
	text << file.rdbuf();
	return gn::json::parse(text.str());
}

}

GN_TEST("extracts, validates and summarizes LLM output exactly as the Node build") {
	const auto cases = expectations();
	std::size_t count = 0;
	for (const auto& item : cases.as_array()) {
		std::vector<std::string> outputs;
		for (const auto& output : item.find("outputs")->as_array()) outputs.push_back(output.as_string());
		const std::string& schema_name = item.find("schema")->as_string();
		const auto schema = schema_name == "ids" ? std::function<Value(const Value&)>(gn::test::id_schema)
												 : gn::test::category_schema({ "impl-design", "review", "general" });
		ScriptedLlm llm(outputs);
		gn::distill::DistillCompletionRequest request;
		request.system_prompt = "Return JSON only.";
		request.prompt = std::string("synthetic input");
		auto actual = Value::object();
		actual.set("outputs", *item.find("outputs"));
		actual.set("schema", schema_name);
		Value outcome_key;
		std::string outcome;
		try {
			outcome = gn::json::stringify(gn::distill::request_validated_json<Value>(llm, request, schema));
			outcome_key = "result";
		} catch (const gn::distill::DistillationOutputError& error) {
			outcome = error.what();
			outcome_key = "error";
		}
		actual.set("prompts", Value(llm.prompts));
		actual.set(outcome_key.as_string(), outcome);
		const std::string actual_text = gn::json::stringify(actual, 2);
		const std::string expected_text = gn::json::stringify(item, 2);
		if (actual_text != expected_text) throw gn::test::Failure("differs\n--- C++\n" + actual_text + "\n--- Node\n" + expected_text);
		++count;
	}
	GN_CHECK(count > 80);
}

GN_TEST_MAIN()
