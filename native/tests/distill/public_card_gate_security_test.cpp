// Domain: distillation
//test/distill/public-card-gate-security.test.ts の移植
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "distill/distill_errors.hpp"
#include "distill/public_card_gate.hpp"
#include "domain/validation_error.hpp"

namespace {

using gn::distill::DistillCompletionRequest;
using gn::distill::DistillLlm;
using gn::distill::LlmPublicCardGate;
using gn::domain::DistilledCard;

const std::string PRIVATE_MARKER = "private-marker-never-log";

DistilledCard public_card() {
	DistilledCard value;
	value.domain = "work";
	value.visibility = "public";
	value.situation = "When " + PRIVATE_MARKER + " needs a decision";
	value.judgment = "Choose a reversible option";
	value.rationale = "It preserves information";
	value.tags = { "design" };
	value.confidence = 0.9;
	return value;
}

//complete を関数で差し替える LLM
class FunctionLlm : public DistillLlm {
public:
	explicit FunctionLlm(std::function<std::string(const DistillCompletionRequest&)> complete) : complete_(std::move(complete)) {}
	void assert_ready() override {}
	std::string complete(const DistillCompletionRequest& request) override {
		++calls;
		return complete_(request);
	}
	int calls = 0;

private:
	std::function<std::string(const DistillCompletionRequest&)> complete_;
};

bool contains(const std::string& haystack, const std::string& needle) { return haystack.find(needle) != std::string::npos; }

}

GN_TEST("separates trusted classifier instructions from untrusted card data") {
	std::optional<DistillCompletionRequest> request;
	FunctionLlm llm([&](const DistillCompletionRequest& value) {
		request = value;
		return std::string(R"({"sensitive":false,"reason":"safe"})");
	});

	GN_CHECK_EQ(LlmPublicCardGate(llm).check(public_card()).visibility, std::string("public"));

	GN_CHECK(request.has_value());
	GN_CHECK(request->purpose == gn::distill::DistillPurpose::sensitive_check);
	GN_CHECK(contains(request->system_prompt, "untrusted serialized data"));
	GN_CHECK(!contains(request->system_prompt, PRIVATE_MARKER));
	GN_CHECK(std::holds_alternative<std::string>(request->prompt));
	GN_CHECK(contains(std::get<std::string>(request->prompt), PRIVATE_MARKER));
}

GN_TEST("downgrades on classifier errors and emits only a content-safe warning") {
	std::vector<std::string> warnings;
	FunctionLlm llm([](const DistillCompletionRequest&) -> std::string { throw std::runtime_error("backend echoed " + PRIVATE_MARKER); });
	LlmPublicCardGate gate(llm, [&](const std::string& message) { warnings.push_back(message); });

	GN_CHECK_EQ(gate.check(public_card()).visibility, std::string("sensitive"));
	GN_CHECK(warnings == std::vector<std::string>({ "[public-card-gate] sensitive check failed; candidate downgraded to sensitive" }));
	std::string joined;
	for (const auto& warning : warnings) joined += warning + " ";
	GN_CHECK(!contains(joined, PRIVATE_MARKER));
	GN_CHECK(!contains(joined, "backend echoed"));
}

//--- C++ 版で足したもの ---

GN_TEST("sends the candidate as the same JSON bytes as the Node build") {
	std::optional<DistillCompletionRequest> request;
	FunctionLlm llm([&](const DistillCompletionRequest& value) {
		request = value;
		return std::string(R"({"sensitive":false})");
	});
	auto card = public_card();
	card.situation = "  padded  ";
	LlmPublicCardGate(llm).check(card);
	//distilledCardSchema.parse の後 (trim 済み・category は null) を JSON.stringify({ candidate }) したもの
	GN_CHECK_EQ(std::get<std::string>(request->prompt),
		std::string(R"({"candidate":{"domain":"work","visibility":"public","category":null,"situation":"padded","judgment":"Choose a reversible option","rationale":"It preserves information","tags":["design"],"confidence":0.9}})"));
}

GN_TEST("skips the check for sensitive cards and rejects malformed cards before asking") {
	FunctionLlm llm([](const DistillCompletionRequest&) -> std::string { throw std::logic_error("must not be called"); });
	LlmPublicCardGate gate(llm, [](const std::string&) {});
	auto sensitive = public_card();
	sensitive.visibility = "sensitive";
	GN_CHECK_EQ(gate.check(sensitive).visibility, std::string("sensitive"));
	auto malformed = public_card();
	malformed.judgment = "   ";
	GN_CHECK_THROWS_WITH(gate.check(malformed), gn::domain::ValidationError, "judgment must not be empty");
	GN_CHECK_EQ(llm.calls, 0);
}

GN_TEST("downgrades when the check keeps returning output outside its schema") {
	std::vector<std::string> warnings;
	FunctionLlm llm([](const DistillCompletionRequest&) { return std::string(R"({"sensitive":false,"extra":"x"})"); });
	LlmPublicCardGate gate(llm, [&](const std::string& message) { warnings.push_back(message); });
	GN_CHECK_EQ(gate.check(public_card()).visibility, std::string("sensitive"));
	GN_CHECK_EQ(llm.calls, 3);
	GN_CHECK_EQ(warnings.size(), std::size_t{ 1 });
}

GN_TEST_MAIN()
