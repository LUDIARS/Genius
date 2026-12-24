// Domain: distillation
//DistillationService の Node 版との突き合わせ (native/tests/tools/distillation-compat.ts が書いた期待値と比べる)
//  用途ごとに出力を決めた偽の LLM と偽の保存先で C++ 版を動かし、LLM への依頼・保存したカード・置き換え・警告・
//  結果か失敗の文面が Node 版と同じかを見る
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "distill/distill_errors.hpp"
#include "distill/distillation_service.hpp"
#include "distill/public_card_gate.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"

namespace {

using gn::distill::DistillCompletionRequest;
using gn::domain::CloneCard;
using gn::domain::CreateCardInput;
using gn::domain::DistilledCard;
using gn::json::Value;

Value expectations() {
	const char* path = std::getenv("GN_DISTILLATION_COMPAT_JSON");
	if (path == nullptr) throw gn::test::Failure("GN_DISTILLATION_COMPAT_JSON is not set");
	std::ifstream file(path, std::ios::binary);
	if (!file) throw gn::test::Failure(std::string("cannot open ") + path);
	std::ostringstream text;
	text << file.rdbuf();
	return gn::json::parse(text.str());
}

std::vector<std::string> strings(const Value& value) {
	std::vector<std::string> out;
	for (const auto& item : value.as_array()) out.push_back(item.as_string());
	return out;
}

//期待値に書かれた (正しい形の) カード
DistilledCard card_from(const Value& value) {
	DistilledCard card;
	card.domain = value.find("domain")->as_string();
	card.visibility = value.find("visibility")->as_string();
	if (const Value* category = value.find("category"); category != nullptr && category->is_string()) card.category = category->as_string();
	card.situation = value.find("situation")->as_string();
	card.judgment = value.find("judgment")->as_string();
	card.rationale = value.find("rationale")->as_string();
	card.tags = strings(*value.find("tags"));
	card.confidence = value.find("confidence")->as_number();
	return card;
}

CloneCard clone_of(const DistilledCard& value, const std::string& id) {
	CloneCard out;
	static_cast<DistilledCard&>(out) = value;
	out.id = id;
	out.source_ref = "memory:old.md#card-001";
	out.source_tier = 1;
	out.created_at = 1;
	out.updated_at = 1;
	return out;
}

class PurposeLlm : public gn::distill::DistillLlm {
public:
	explicit PurposeLlm(std::map<std::string, std::vector<std::string>> queues) : queues_(std::move(queues)) {}
	void assert_ready() override {}
	std::string complete(const DistillCompletionRequest& request) override {
		const std::string purpose(gn::distill::purpose_name(request.purpose));
		auto record = Value::object();
		record.set("purpose", purpose);
		record.set("systemPrompt", request.system_prompt);
		record.set("prompt", std::get<std::string>(request.prompt));
		requests.push_back(std::move(record));
		const auto& queue = queues_.at(purpose);
		if (queue.empty()) throw std::runtime_error("no " + purpose + " output");
		const std::size_t index = std::min(used_[purpose]++, queue.size() - 1);
		return queue[index];
	}
	Value::Array requests;

private:
	std::map<std::string, std::vector<std::string>> queues_;
	std::map<std::string, std::size_t> used_;
};

class RecordingGateway : public gn::distill::DistillationCardGateway {
public:
	explicit RecordingGateway(std::optional<DistilledCard> duplicate) : duplicate_(std::move(duplicate)) {}
	std::optional<CloneCard> find_by_source_ref(const std::string& source_ref) override {
		const auto found = stored_.find(source_ref);
		if (found == stored_.end()) return std::nullopt;
		return found->second;
	}
	std::optional<CloneCard> find_duplicate(const DistilledCard&, double) override {
		if (!duplicate_) return std::nullopt;
		return clone_of(*duplicate_, "01OLD");
	}
	CloneCard save_checked(const CreateCardInput& input) override {
		saved.push_back(normalized(input));
		CloneCard card = clone_of(input, "01TEST" + std::to_string(saved.size()));
		card.source_ref = input.source_ref;
		stored_.insert_or_assign(input.source_ref, card);
		return card;
	}
	CloneCard replace_checked(const CreateCardInput& input, const std::string& card_id) override {
		const CloneCard card = save_checked(input);
		superseded.push_back(Value(Value::Array{ card_id, card.id }));
		return card;
	}
	Value::Array saved;
	Value::Array superseded;

private:
	static Value normalized(const CreateCardInput& input) {
		auto out = Value::object();
		out.set("domain", input.domain);
		out.set("visibility", input.visibility);
		out.set("category", input.category ? Value(*input.category) : Value());
		out.set("situation", input.situation);
		out.set("judgment", input.judgment);
		out.set("rationale", input.rationale);
		out.set("tags", Value(Value::Array(input.tags.begin(), input.tags.end())));
		out.set("confidence", input.confidence);
		out.set("sourceRef", input.source_ref);
		out.set("sourceTier", input.source_tier);
		out.set("discardReason", input.discard_reason ? Value(*input.discard_reason) : Value());
		return out;
	}

	std::optional<DistilledCard> duplicate_;
	std::map<std::string, CloneCard> stored_;
};

class RecordingSink : public gn::elegantia::SavedCardSink {
public:
	void on_card_saved(const CloneCard& card) override { ids.push_back(card.id); }
	Value::Array ids;
};

gn::readers::SourceDocument document() {
	gn::readers::SourceDocument value;
	value.descriptor.source = "memory";
	value.descriptor.tier = 1;
	value.descriptor.locator = "fixture.md";
	value.descriptor.mtime_ms = 1;
	value.descriptor.size_bytes = 10;
	value.source_ref = "memory:fixture.md";
	value.title = "Fixture";
	value.content = std::string("A choice and its rationale");
	return value;
}

Value run(const Value& scenario) {
	PurposeLlm llm({
		{ "cards", strings(*scenario.find("cards")) },
		{ "sensitive-check", strings(*scenario.find("sensitive")) },
		{ "merge-check", strings(*scenario.find("merge")) },
	});
	const Value& duplicate = *scenario.find("duplicate");
	RecordingGateway gateway(duplicate.is_null() ? std::nullopt : std::optional<DistilledCard>(card_from(duplicate)));
	Value::Array warnings;
	gn::distill::LlmPublicCardGate gate(llm, [&](const std::string& message) { warnings.push_back(message); });
	RecordingSink sink;
	gn::distill::DistillationServiceOptions options;
	options.card_gateway = &gateway;
	options.category_names = { "impl-design", "review", "general" };
	options.llm = &llm;
	options.prompt = "extract";
	options.public_card_gate = &gate;
	options.saved_card_sink = &sink;
	gn::distill::DistillationService service(options);

	auto actual = Value::object();
	for (const char* key : { "name", "mode", "cards", "sensitive", "merge", "duplicate" }) actual.set(key, *scenario.find(key));
	Value outcome;
	std::string outcome_key = "result";
	try {
		outcome = Value::object();
		if (scenario.find("mode")->as_string() == "distill") {
			const auto result = service.distill(document());
			outcome.set("cardsCreated", result.cards_created);
			outcome.set("cardsMerged", result.cards_merged);
		} else {
			outcome.set("cardsDiscarded", service.distill_discarded(document(), "ended-session").cards_discarded);
		}
	} catch (const gn::distill::DistillationOutputError& error) {
		outcome = error.what();
		outcome_key = "error";
	}
	actual.set("requests", Value(llm.requests));
	actual.set("saved", Value(gateway.saved));
	actual.set("superseded", Value(gateway.superseded));
	actual.set("warnings", Value(warnings));
	actual.set("notified", Value(sink.ids));
	actual.set(outcome_key, outcome);
	return actual;
}

}

GN_TEST("distills, checks and merges LLM output exactly as the Node build") {
	std::size_t count = 0;
	const Value scenarios = expectations();
	for (const auto& scenario : scenarios.as_array()) {
		std::string actual;
		try {
			actual = gn::json::stringify(run(scenario), 2);
		} catch (const std::exception& error) {
			throw gn::test::Failure(scenario.find("name")->as_string() + ": " + error.what());
		}
		const std::string expected = gn::json::stringify(scenario, 2);
		if (actual != expected) throw gn::test::Failure("differs\n--- C++\n" + actual + "\n--- Node\n" + expected);
		++count;
	}
	GN_CHECK(count > 50);
}

GN_TEST_MAIN()
