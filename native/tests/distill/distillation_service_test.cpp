// Domain: distillation
//test/distill/distillation-service.test.ts の移植
#include <algorithm>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "distill/distill_errors.hpp"
#include "distill/distillation_service.hpp"
#include "distill/public_card_gate.hpp"
#include "domain/distilled_card_json.hpp"
#include "json/stringify.hpp"

namespace {

using gn::distill::DistillationCardGateway;
using gn::distill::DistillationResult;
using gn::distill::DistillationService;
using gn::distill::DistillCompletionRequest;
using gn::distill::DistillLlm;
using gn::distill::DistillPurpose;
using gn::distill::LlmPublicCardGate;
using gn::domain::CloneCard;
using gn::domain::CreateCardInput;
using gn::domain::DistilledCard;
using gn::json::Value;

class QueueLlm : public DistillLlm {
public:
	explicit QueueLlm(std::vector<std::string> responses) : responses_(responses.begin(), responses.end()) {}
	void assert_ready() override {}
	std::string complete(const DistillCompletionRequest& request) override {
		requests.push_back(request);
		if (responses_.empty()) throw std::runtime_error("Fake LLM response queue exhausted");
		std::string response = responses_.front();
		responses_.pop_front();
		return response;
	}
	std::vector<DistillPurpose> purposes() const {
		std::vector<DistillPurpose> out;
		for (const auto& request : requests) out.push_back(request.purpose);
		return out;
	}
	std::vector<DistillCompletionRequest> requests;

private:
	std::deque<std::string> responses_;
};

class FakeCardGateway : public DistillationCardGateway {
public:
	std::optional<CloneCard> find_by_source_ref(const std::string& source_ref) override {
		const auto found = by_source_ref_.find(source_ref);
		if (found == by_source_ref_.end()) return std::nullopt;
		return found->second;
	}
	std::optional<CloneCard> find_duplicate(const DistilledCard&, double) override { return duplicate; }
	CloneCard save_checked(const CreateCardInput& input) override {
		if (const auto existing = find_by_source_ref(input.source_ref)) return *existing;
		saved.push_back(input);
		CloneCard card;
		static_cast<DistilledCard&>(card) = input;
		card.id = "01TEST" + std::to_string(saved.size());
		card.source_ref = input.source_ref;
		card.source_tier = input.source_tier;
		card.decided_by = input.decided_by;
		if (input.discard_reason) card.discarded_at = 1;
		card.discard_reason = input.discard_reason;
		card.created_at = 1;
		card.updated_at = 1;
		cards.push_back(card);
		by_source_ref_.emplace(input.source_ref, card);
		return card;
	}
	CloneCard replace_checked(const CreateCardInput& input, const std::string& card_id) override {
		const CloneCard replacement = save_checked(input);
		superseded.emplace_back(card_id, replacement.id);
		return replacement;
	}

	std::vector<CreateCardInput> saved;
	std::vector<CloneCard> cards;
	std::vector<std::pair<std::string, std::string>> superseded;
	std::optional<CloneCard> duplicate;

private:
	std::map<std::string, CloneCard> by_source_ref_;
};

class RecordingSink : public gn::elegantia::SavedCardSink {
public:
	void on_card_saved(const CloneCard& card) override { ids.push_back(card.id); }
	std::vector<std::string> ids;
};

//createService と同じ組み立て。gate は同じ LLM を使う (TS のテストと同じ)
struct Fixture {
	Fixture(FakeCardGateway& gateway, QueueLlm& llm, gn::elegantia::SavedCardSink* sink = nullptr)
		: gate(llm, [](const std::string&) {}), service(options(gateway, llm, sink)) {}

	gn::distill::DistillationServiceOptions options(FakeCardGateway& gateway, QueueLlm& llm, gn::elegantia::SavedCardSink* sink) {
		gn::distill::DistillationServiceOptions value;
		value.card_gateway = &gateway;
		value.category_names = { "impl-design", "review", "general" };
		value.llm = &llm;
		value.prompt = "extract";
		value.public_card_gate = &gate;
		value.saved_card_sink = sink;
		return value;
	}

	LlmPublicCardGate gate;
	DistillationService service;
};

DistilledCard card(const std::string& visibility, std::optional<std::string> category = std::string("impl-design")) {
	DistilledCard value;
	value.domain = "work";
	value.visibility = visibility;
	value.category = std::move(category);
	value.situation = "When two implementation paths are viable";
	value.judgment = "Choose the path with explicit failure modes";
	value.rationale = "It keeps defects observable";
	value.tags = { "design" };
	value.confidence = 0.9;
	return value;
}

DistilledCard with_judgment(DistilledCard value, std::string judgment) {
	value.judgment = std::move(judgment);
	return value;
}

DistilledCard with_rationale(DistilledCard value, std::string rationale) {
	value.rationale = std::move(rationale);
	return value;
}

std::string cards_json(const std::vector<DistilledCard>& cards) {
	Value::Array items;
	for (const auto& item : cards) items.push_back(gn::domain::distilled_card_json(item));
	auto envelope = Value::object();
	envelope.set("cards", Value(std::move(items)));
	return gn::json::stringify(envelope);
}

std::string merge_json(const DistilledCard& merged) {
	auto envelope = Value::object();
	envelope.set("merge", true);
	envelope.set("card", gn::domain::distilled_card_json(merged));
	return gn::json::stringify(envelope);
}

CloneCard clone_card(const DistilledCard& value, const std::string& id) {
	CloneCard out;
	static_cast<DistilledCard&>(out) = value;
	out.id = id;
	out.source_ref = "memory:old.md#card-001";
	out.source_tier = 1;
	out.created_at = 1;
	out.updated_at = 1;
	return out;
}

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

const std::string& prompt_text(const DistillCompletionRequest& request) { return std::get<std::string>(request.prompt); }

bool contains(const std::string& haystack, const std::string& needle) { return haystack.find(needle) != std::string::npos; }

//  /^memory:fixture\.md#card-sha256-[a-f0-9]{64}$/
bool is_anchored_ref(const std::string& value) {
	const std::string prefix = "memory:fixture.md#card-sha256-";
	if (value.size() != prefix.size() + 64 || value.compare(0, prefix.size(), prefix) != 0) return false;
	return std::all_of(value.begin() + static_cast<std::ptrdiff_t>(prefix.size()), value.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

DistillationResult result(int created, int merged) { return { created, merged }; }

}

GN_TEST("validates cards and downgrades a public card when the second check flags it") {
	QueueLlm llm({ cards_json({ card("public") }), R"({"sensitive":true,"reason":"private context"})" });
	FakeCardGateway gateway;
	Fixture fixture(gateway, llm);

	GN_CHECK(fixture.service.distill(document()) == result(1, 0));
	GN_CHECK_EQ(gateway.saved.at(0).visibility, std::string("sensitive"));
	GN_CHECK(is_anchored_ref(gateway.saved.at(0).source_ref));
	GN_CHECK(llm.purposes() == std::vector<DistillPurpose>({ DistillPurpose::cards, DistillPurpose::sensitive_check }));
	GN_CHECK(contains(llm.requests.at(0).system_prompt, "untrusted document data"));
	GN_CHECK(!contains(llm.requests.at(0).system_prompt, "A choice and its rationale"));
	GN_CHECK_EQ(prompt_text(llm.requests.at(0)), std::string("A choice and its rationale"));
}

GN_TEST("merges a same-quadrant duplicate and supersedes the previous card") {
	const auto incoming = card("sensitive");
	const auto merged = with_judgment(card("sensitive"), "Prefer the reversible option");
	QueueLlm llm({ cards_json({ incoming }), merge_json(merged) });
	FakeCardGateway gateway;
	gateway.duplicate = clone_card(incoming, "01OLD");
	Fixture fixture(gateway, llm);

	GN_CHECK(fixture.service.distill(document()) == result(1, 1));
	GN_CHECK_EQ(gateway.saved.at(0).judgment, std::string("Prefer the reversible option"));
	GN_CHECK(gateway.superseded == (std::vector<std::pair<std::string, std::string>>{ { "01OLD", "01TEST1" } }));
	const auto merge_request = std::find_if(llm.requests.begin(), llm.requests.end(), [](const auto& r) { return r.purpose == DistillPurpose::merge_check; });
	GN_CHECK(merge_request != llm.requests.end());
	GN_CHECK(contains(merge_request->system_prompt, "untrusted card data"));
	GN_CHECK(!contains(merge_request->system_prompt, "Choose the path with explicit failure modes"));
	GN_CHECK(contains(prompt_text(*merge_request), "Choose the path with explicit failure modes"));
	GN_CHECK(!contains(prompt_text(*merge_request), "Prefer the reversible option"));
}

GN_TEST("hands every saved card (new and merged) to the saved-card sink") {
	RecordingSink sink;
	QueueLlm llm({
		cards_json({ card("sensitive") }),
		cards_json({ with_judgment(card("sensitive"), "Prefer the reversible option") }),
		merge_json(with_judgment(card("sensitive"), "Merged")),
	});
	FakeCardGateway gateway;
	Fixture fixture(gateway, llm, &sink);

	fixture.service.distill(document());
	gateway.duplicate = gateway.cards.at(0);
	fixture.service.distill(document());

	GN_CHECK(sink.ids == std::vector<std::string>({ "01TEST1", "01TEST2" }));
	GN_CHECK(gateway.superseded == (std::vector<std::pair<std::string, std::string>>{ { "01TEST1", "01TEST2" } }));
}

GN_TEST("re-offers an already stored card to the sink so a lost enqueue is recovered") {
	RecordingSink sink;
	const std::string payload = cards_json({ card("sensitive") });
	QueueLlm llm({ payload, payload });
	FakeCardGateway gateway;
	Fixture fixture(gateway, llm, &sink);

	fixture.service.distill(document());
	GN_CHECK(fixture.service.distill(document()) == result(0, 0));

	GN_CHECK(sink.ids == std::vector<std::string>({ "01TEST1", "01TEST1" }));
}

GN_TEST("checks merged public content again before persistence") {
	const auto incoming = card("public");
	const auto merged = with_rationale(card("public"), "Contains newly merged private context");
	QueueLlm llm({ cards_json({ incoming }), R"({"sensitive":false})", merge_json(merged), R"({"sensitive":true,"reason":"merged content is private"})" });
	FakeCardGateway gateway;
	gateway.duplicate = clone_card(incoming, "01OLD");
	Fixture fixture(gateway, llm);

	GN_CHECK(fixture.service.distill(document()) == result(1, 1));
	GN_CHECK_EQ(gateway.saved.at(0).visibility, std::string("sensitive"));
	GN_CHECK(llm.purposes() == std::vector<DistillPurpose>({ DistillPurpose::cards, DistillPurpose::sensitive_check, DistillPurpose::merge_check,
		DistillPurpose::sensitive_check }));
}

GN_TEST("keeps a distinct incoming card when the duplicate candidate is not mergeable") {
	const auto incoming = card("sensitive");
	QueueLlm llm({ cards_json({ incoming }), R"({"merge":false})" });
	FakeCardGateway gateway;
	gateway.duplicate = clone_card(incoming, "01OLD");
	Fixture fixture(gateway, llm);

	GN_CHECK(fixture.service.distill(document()) == result(1, 0));
	GN_CHECK_EQ(gateway.saved.size(), std::size_t{ 1 });
	GN_CHECK(gateway.superseded.empty());
}

GN_TEST("uses content anchors so unchanged retries and card reordering are idempotent") {
	const auto first = with_judgment(card("sensitive"), "Prefer explicit contracts");
	const auto second = with_judgment(card("sensitive"), "Prefer reversible changes");
	QueueLlm llm({ cards_json({ first, second }), cards_json({ second, first }) });
	FakeCardGateway gateway;
	Fixture fixture(gateway, llm);

	GN_CHECK(fixture.service.distill(document()) == result(2, 0));
	std::vector<std::string> initial;
	for (const auto& saved : gateway.saved) initial.push_back(saved.source_ref);
	std::sort(initial.begin(), initial.end());
	GN_CHECK(fixture.service.distill(document()) == result(0, 0));

	GN_CHECK_EQ(gateway.saved.size(), std::size_t{ 2 });
	std::vector<std::string> after;
	for (const auto& saved : gateway.saved) after.push_back(saved.source_ref);
	std::sort(after.begin(), after.end());
	GN_CHECK(after == initial);
	GN_CHECK_EQ(std::set<std::string>(initial.begin(), initial.end()).size(), std::size_t{ 2 });
}

GN_TEST("creates a new content anchor and supersedes a mergeable changed card") {
	const auto original = with_rationale(card("sensitive"), "It keeps failures observable");
	const auto changed = with_rationale(card("sensitive"), "It keeps failures observable and recovery explicit");
	const auto merged = with_rationale(card("sensitive"), "It preserves observable failures and explicit recovery");
	QueueLlm llm({ cards_json({ original }), cards_json({ changed }), merge_json(merged) });
	FakeCardGateway gateway;
	Fixture fixture(gateway, llm);

	GN_CHECK(fixture.service.distill(document()) == result(1, 0));
	gateway.duplicate = gateway.cards.at(0);
	GN_CHECK(fixture.service.distill(document()) == result(1, 1));

	GN_CHECK_EQ(gateway.saved.size(), std::size_t{ 2 });
	GN_CHECK(gateway.saved.at(0).source_ref != gateway.saved.at(1).source_ref);
	GN_CHECK(gateway.superseded == (std::vector<std::pair<std::string, std::string>>{ { "01TEST1", "01TEST2" } }));
}

GN_TEST("retries invalid JSON twice and then fails explicitly") {
	QueueLlm llm({ "not-json", "still-not-json", "[]" });
	FakeCardGateway gateway;
	Fixture fixture(gateway, llm);

	GN_CHECK_THROWS_WITH(fixture.service.distill(document()), gn::distill::DistillationOutputError, "after 3 attempts");
	GN_CHECK_EQ(llm.requests.size(), std::size_t{ 3 });
}

GN_TEST("persists a category chosen from the controlled vocabulary") {
	QueueLlm llm({ cards_json({ card("sensitive", "review") }) });
	FakeCardGateway gateway;
	Fixture fixture(gateway, llm);

	fixture.service.distill(document());

	GN_CHECK(gateway.saved.at(0).category == std::optional<std::string>("review"));
}

GN_TEST("rejects a category outside the controlled vocabulary instead of coercing it") {
	const std::string off_vocabulary = cards_json({ card("sensitive", "not-a-real-category") });
	QueueLlm llm({ off_vocabulary, off_vocabulary, off_vocabulary });
	FakeCardGateway gateway;
	Fixture fixture(gateway, llm);

	GN_CHECK_THROWS_WITH(fixture.service.distill(document()), gn::distill::DistillationOutputError, "after 3 attempts");
	GN_CHECK(gateway.saved.empty());
}

GN_TEST("rejects a card with a missing category") {
	auto without_category = gn::domain::distilled_card_json(card("sensitive"));
	auto stripped = Value::object();
	for (const auto& member : without_category.members()) {
		if (member.key != "category") stripped.set(member.key, member.value);
	}
	Value::Array items{ stripped };
	auto envelope = Value::object();
	envelope.set("cards", Value(std::move(items)));
	const std::string payload = gn::json::stringify(envelope);
	QueueLlm llm({ payload, payload, payload });
	FakeCardGateway gateway;
	Fixture fixture(gateway, llm);

	GN_CHECK_THROWS_WITH(fixture.service.distill(document()), gn::distill::DistillationOutputError, "after 3 attempts");
	GN_CHECK(gateway.saved.empty());
}

//--- C++ 版で足したもの ---

GN_TEST("anchors the source ref on the same digest as the Node build") {
	//Node: createHash("sha256").update(JSON.stringify({domain,visibility,situation,judgment,rationale,tags,confidence})).digest("hex")
	//  を card("sensitive") に当てた値 (category は digest に入らない)
	const std::string expected = "memory:fixture.md#card-sha256-9bb4733e210c1b3b3f02fc3d59af43ed5ec81bb3a0268220c0491f4618756434";
	GN_CHECK_EQ(gn::distill::content_anchored_source_ref("memory:fixture.md", card("sensitive")), expected);
	GN_CHECK_EQ(gn::distill::content_anchored_source_ref("memory:fixture.md", card("sensitive", "review")), expected);
}

GN_TEST("stores unanswered judgments as discarded without merging or notifying the sink") {
	RecordingSink sink;
	const std::string payload = cards_json({ card("sensitive") });
	QueueLlm llm({ payload, payload });
	FakeCardGateway gateway;
	gateway.duplicate = clone_card(card("sensitive"), "01OLD");
	Fixture fixture(gateway, llm, &sink);

	GN_CHECK(fixture.service.distill_discarded(document(), "ended-session") == gn::distill::DiscardedDistillationResult{ 1 });
	GN_CHECK(gateway.saved.at(0).discard_reason == std::optional<std::string>("ended-session"));
	GN_CHECK(gateway.superseded.empty());
	GN_CHECK(sink.ids.empty());
	//同じ source_ref が既にあれば触らず数えない
	GN_CHECK(fixture.service.distill_discarded(document(), "ended-session") == gn::distill::DiscardedDistillationResult{ 0 });
	GN_CHECK(llm.purposes() == std::vector<DistillPurpose>({ DistillPurpose::cards, DistillPurpose::cards }));
}

GN_TEST("rejects an empty prompt and an invalid category vocabulary at construction") {
	QueueLlm llm({});
	FakeCardGateway gateway;
	LlmPublicCardGate gate(llm, [](const std::string&) {});
	gn::distill::DistillationServiceOptions options;
	options.card_gateway = &gateway;
	options.llm = &llm;
	options.public_card_gate = &gate;
	options.category_names = { "general" };
	options.prompt = " \n\t";
	GN_CHECK_THROWS_WITH(DistillationService{ options }, std::invalid_argument, "Distillation prompt must not be empty");
	options.prompt = "extract";
	options.category_names = {};
	GN_CHECK_THROWS_WITH(DistillationService{ options }, std::invalid_argument, "Category vocabulary must not be empty");
	options.category_names = { "general", " " };
	GN_CHECK_THROWS_WITH(DistillationService{ options }, std::invalid_argument, "Category vocabulary must not contain empty names");
}

GN_TEST_MAIN()
