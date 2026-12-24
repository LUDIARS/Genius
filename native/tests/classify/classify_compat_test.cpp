// Domain: distillation
//TextLlmClassifier の Node 版との突き合わせ (native/tests/tools/classify-compat.ts が書いた期待値と比べる)
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "classify/text_llm_classifier.hpp"
#include "distill/distill_errors.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"

namespace {

using gn::classify::ClassifyPurpose;
using gn::json::Value;

Value expectations() {
	const char* path = std::getenv("GN_CLASSIFY_COMPAT_JSON");
	if (path == nullptr) throw gn::test::Failure("GN_CLASSIFY_COMPAT_JSON is not set");
	std::ifstream file(path, std::ios::binary);
	if (!file) throw gn::test::Failure(std::string("cannot open ") + path);
	std::ostringstream text;
	text << file.rdbuf();
	return gn::json::parse(text.str());
}

ClassifyPurpose purpose_of(const std::string& name) {
	for (auto purpose : { ClassifyPurpose::categorize, ClassifyPurpose::contradiction_check, ClassifyPurpose::seat_classify, ClassifyPurpose::quality_route }) {
		if (gn::classify::purpose_name(purpose) == name) return purpose;
	}
	throw gn::test::Failure("unknown purpose " + name);
}

class ScriptedLlm : public gn::distill::DistillLlm {
public:
	explicit ScriptedLlm(std::vector<std::string> outputs) : outputs_(std::move(outputs)) {}
	void assert_ready() override {}
	std::string complete(const gn::distill::DistillCompletionRequest& request) override {
		auto record = Value::object();
		record.set("purpose", std::string(gn::distill::purpose_name(request.purpose)));
		record.set("systemPrompt", request.system_prompt);
		record.set("prompt", std::get<std::string>(request.prompt));
		requests.push_back(std::move(record));
		return outputs_[std::min(index_++, outputs_.size() - 1)];
	}
	Value::Array requests;

private:
	std::vector<std::string> outputs_;
	std::size_t index_ = 0;
};

Value run(const Value& scenario) {
	std::vector<std::string> outputs;
	for (const auto& output : scenario.find("outputs")->as_array()) outputs.push_back(output.as_string());
	ScriptedLlm llm(outputs);
	gn::classify::TextLlmClassifier classifier(llm);
	auto fill = [&](gn::classify::ClassifyRequest& request) {
		request.purpose = purpose_of(scenario.find("purpose")->as_string());
		request.instructions = scenario.find("instructions")->as_string();
		request.evidence = *scenario.find("evidence");
		request.disclosure = gn::classify::Disclosure::local_only;
	};
	auto actual = Value::object();
	for (const auto& member : scenario.members()) {
		if (member.key == "requests" || member.key == "result" || member.key == "error") continue;
		actual.set(member.key, member.value);
	}
	Value outcome;
	std::string key = "result";
	try {
		outcome = Value::object();
		if (scenario.find("kind")->as_string() == "noul") {
			gn::classify::NoulRequest request;
			fill(request);
			request.threshold = 0.6;
			if (const Value& criteria = *scenario.find("criteria"); !criteria.is_null()) {
				gn::classify::NoulCriteria value;
				if (const Value* t = criteria.find("true")) value.true_means = t->as_string();
				if (const Value* f = criteria.find("false")) value.false_means = f->as_string();
				request.criteria = value;
			}
			const auto judgment = classifier.noul(request);
			outcome.set("yes", judgment.yes);
			outcome.set("probability", judgment.probability);
		} else {
			gn::classify::ChoiceRequest request;
			fill(request);
			for (const auto& pair : scenario.find("labels")->as_array()) {
				const Value& description = pair.as_array().at(1);
				request.labels.push_back({ pair.as_array().at(0).as_string(), description.is_null() ? std::nullopt : std::optional<std::string>(description.as_string()) });
			}
			const auto judgment = classifier.choice(request);
			outcome.set("label", judgment.label);
			outcome.set("confidence", judgment.confidence);
		}
	} catch (const gn::distill::DistillationOutputError& error) {
		outcome = std::string("DistillationOutputError: ") + error.what();
		key = "error";
	} catch (const gn::classify::ClassificationError& error) {
		outcome = std::string("ClassificationError: ") + error.what();
		key = "error";
	}
	actual.set("requests", Value(llm.requests));
	actual.set(key, outcome);
	return actual;
}

}

GN_TEST("classifies LLM output exactly as the Node build") {
	const Value scenarios = expectations();
	std::size_t count = 0;
	for (const auto& scenario : scenarios.as_array()) {
		const std::string actual = gn::json::stringify(run(scenario), 2);
		const std::string expected = gn::json::stringify(scenario, 2);
		if (actual != expected) throw gn::test::Failure("differs\n--- C++\n" + actual + "\n--- Node\n" + expected);
		++count;
	}
	GN_CHECK(count > 20);
}

GN_TEST_MAIN()
