// Domain: distillation
//test/distill/prompt-calibration.test.ts の移植
//  prompts/distill.md の見本 (```json の囲み) が DistilledCard の形と合っているか、出力を安定させる指示が
//  消えていないかを見る。LLM は呼ばない
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "distill/category_vocabulary.hpp"
#include "domain/card_schema.hpp"
#include "json/parse.hpp"
#include "text/js_string.hpp"

namespace {

using gn::json::Value;

std::string read_prompt() {
	std::ifstream file(GN_DISTILL_PROMPT, std::ios::binary);
	if (!file) throw gn::test::Failure("cannot open " GN_DISTILL_PROMPT);
	std::ostringstream text;
	text << file.rdbuf();
	return text.str();
}

const std::string& prompt_text() {
	static const std::string text = read_prompt();
	return text;
}

//  /```json\s*([\s\S]*?)```/g の各一致の 1 番目を trim したもの
std::vector<std::string> extract_json_fences(const std::string& text) {
	std::vector<std::string> blocks;
	const std::string open = "```json";
	for (std::size_t at = text.find(open); at != std::string::npos; at = text.find(open, at)) {
		const std::size_t body = at + open.size();
		const std::size_t close = text.find("```", body);
		if (close == std::string::npos) break;
		blocks.push_back(gn::text::js_trim(text.substr(body, close - body)));
		at = close + 3;
	}
	return blocks;
}

const std::vector<std::string>& fences() {
	static const std::vector<std::string> blocks = extract_json_fences(prompt_text());
	return blocks;
}

//z.object({ cards: z.array(distilledCardSchema) }).parse(value) の代わり。形が合わなければ投げる
std::vector<gn::domain::DistilledCard> parse_card_array(const Value& value) {
	const Value* cards = value.find("cards");
	if (cards == nullptr || !cards->is_array()) throw gn::test::Failure("cards is not an array");
	std::vector<gn::domain::DistilledCard> out;
	for (const auto& item : cards->as_array()) {
		auto text = [&](const char* key) {
			const Value* field = item.find(key);
			if (field == nullptr || !field->is_string()) throw gn::test::Failure(std::string(key) + " is not a string");
			return field->as_string();
		};
		gn::domain::DistilledCard card;
		card.domain = text("domain");
		card.visibility = text("visibility");
		if (const Value* category = item.find("category"); category != nullptr && !category->is_null()) {
			if (!category->is_string()) throw gn::test::Failure("category is not a string");
			card.category = category->as_string();
		}
		card.situation = text("situation");
		card.judgment = text("judgment");
		card.rationale = text("rationale");
		if (const Value* tags = item.find("tags"); tags != nullptr) {
			if (!tags->is_array()) throw gn::test::Failure("tags is not an array");
			for (const auto& tag : tags->as_array()) {
				if (!tag.is_string()) throw gn::test::Failure("tag is not a string");
				card.tags.push_back(tag.as_string());
			}
		}
		const Value* confidence = item.find("confidence");
		if (confidence == nullptr || !confidence->is_number()) throw gn::test::Failure("confidence is not a number");
		card.confidence = confidence->as_number();
		out.push_back(gn::domain::parse_distilled_card(card));
	}
	return out;
}

bool contains(const std::string& haystack, const std::string& needle) { return haystack.find(needle) != std::string::npos; }

//  /[A-Za-z]:[\\/]Users[\\/]/
bool has_windows_users_path(const std::string& text) {
	auto slash = [](char c) { return c == '\\' || c == '/'; };
	for (std::size_t i = 0; i + 9 <= text.size(); ++i) {
		const char drive = text[i];
		if (!((drive >= 'A' && drive <= 'Z') || (drive >= 'a' && drive <= 'z')) || text[i + 1] != ':' || !slash(text[i + 2])) continue;
		if (text.compare(i + 3, 5, "Users") == 0 && slash(text[i + 8])) return true;
	}
	return false;
}

std::string lower(std::string text) {
	for (auto& c : text) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
	return text;
}

}

GN_TEST("ships at least a positive and an empty-result few-shot example") { GN_CHECK(fences().size() >= 2); }

GN_TEST("every fenced JSON example parses and matches the distilled card schema") {
	for (const auto& fence : fences()) {
		try {
			parse_card_array(gn::json::parse(fence));
		} catch (const std::exception& error) {
			throw gn::test::Failure("example did not match schema: " + fence + " (" + error.what() + ")");
		}
	}
}

GN_TEST("includes an example with a real extraction (non-empty cards array)") {
	bool found = false;
	for (const auto& fence : fences()) found = found || !gn::json::parse(fence).find("cards")->as_array().empty();
	GN_CHECK(found);
}

GN_TEST("includes an example for the no-decision case (empty cards array)") {
	bool found = false;
	for (const auto& fence : fences()) found = found || gn::json::parse(fence).find("cards")->as_array().empty();
	GN_CHECK(found);
}

GN_TEST("includes a synthetic issue-discovery calibration example") {
	bool found = false;
	for (const auto& fence : fences()) {
		for (const auto& card : parse_card_array(gn::json::parse(fence))) found = found || card.category == std::optional<std::string>("issue-discovery");
	}
	GN_CHECK(found);
}

GN_TEST("documents every required output field") {
	for (const char* field : { "situation", "judgment", "rationale", "tags", "domain", "visibility", "category", "confidence" }) {
		GN_CHECK(contains(prompt_text(), std::string("`") + field + "`"));
	}
}

GN_TEST("carries the category vocabulary placeholder instead of a hardcoded list") {
	GN_CHECK(contains(prompt_text(), "{{category-vocabulary}}"));
	GN_CHECK(contains(gn::distill::render_distill_prompt(prompt_text(), { { "impl-design", "implementation judgments", 1 } }),
		"- `impl-design` — implementation judgments"));
}

GN_TEST("renders operator-supplied descriptions literally, without replacement patterns") {
	GN_CHECK(contains(gn::distill::render_distill_prompt(prompt_text(), { { "budget", "costs in $$ and $& terms", 1 } }),
		"- `budget` — costs in $$ and $& terms"));
}

GN_TEST("instructs raw JSON only, with no Markdown fences in the model's real output") {
	GN_CHECK(contains(lower(prompt_text()), "raw json only"));
	GN_CHECK(contains(lower(prompt_text()), "no markdown code fences"));
}

GN_TEST("instructs an empty cards array when no counterfactual decision is present") { GN_CHECK(contains(prompt_text(), R"({"cards": []})")); }

GN_TEST("prohibits copying identifying details into a card") {
	const std::string text = lower(prompt_text());
	GN_CHECK(contains(text, "email"));
	GN_CHECK(contains(text, "credentials"));
	GN_CHECK(contains(text, "absolute filesystem paths"));
}

GN_TEST("does not itself leak a real local filesystem path") {
	GN_CHECK(!has_windows_users_path(prompt_text()));
	GN_CHECK(!contains(lower(prompt_text()), "e:\\document") && !contains(lower(prompt_text()), "e:/document"));
}

//--- C++ 版で足したもの ---

GN_TEST("replaces every placeholder and rejects a template or vocabulary that cannot be rendered") {
	const std::vector<gn::domain::CardCategory> categories{ { "a", "x", 1 }, { "b", "y", 1 } };
	GN_CHECK_EQ(gn::distill::render_distill_prompt("[{{category-vocabulary}}] [{{category-vocabulary}}]", categories),
		std::string("[- `a` — x\n- `b` — y] [- `a` — x\n- `b` — y]"));
	GN_CHECK_THROWS_WITH(gn::distill::render_distill_prompt("no placeholder", categories), std::invalid_argument,
		"Distillation prompt template is missing the {{category-vocabulary}} placeholder");
	GN_CHECK_THROWS_WITH(gn::distill::render_distill_prompt("{{category-vocabulary}}", {}), std::invalid_argument, "Category vocabulary must not be empty");
}

GN_TEST_MAIN()
