// Domain: active-questioning
//質問の型・入力の検証・LLM の出力の検証 (test/questions/question-queue.test.ts の splitCardPairId と、C++ 版で足したケース)
#include <string>

#include "check.hpp"
#include "distill/schema_issue.hpp"
#include "domain/validation_error.hpp"
#include "json/parse.hpp"
#include "questions/generated_question_schema.hpp"
#include "questions/question_schema.hpp"
#include "questions/question_types.hpp"
#include "questions/shaped_answer_schema.hpp"

using namespace gn::questions;

namespace {

GeneratedQuestion question() {
	return GeneratedQuestion{ .question = "  Which judgment applies here?  ", .context = "The corpus disagrees", .category = "review", .domain = "work",
		.visibility = "sensitive", .gap_kind = "low-confidence", .targets = { { "card", " CARD1 " } } };
}

std::vector<std::string> issue_codes(const gn::distill::SchemaError& error) {
	std::vector<std::string> codes;
	for (const auto& issue : error.issues()) {
		std::string path;
		for (const auto& part : issue.path) path += (path.empty() ? "" : ".") + part;
		codes.push_back(path + ":" + issue.code);
	}
	return codes;
}

}

GN_TEST("rejects a non-canonical card-pair id rather than half-reading it") {
	GN_CHECK_THROWS_WITH(split_card_pair_id("CARDB:CARDA"), std::runtime_error, "not canonical");
	GN_CHECK_THROWS_WITH(split_card_pair_id("CARDA"), std::runtime_error, "Malformed");
	GN_CHECK_THROWS_WITH(split_card_pair_id("A:B:C"), std::runtime_error, "Malformed");
	GN_CHECK_THROWS_WITH(split_card_pair_id("CARDA:"), std::invalid_argument, "must not be empty");
	GN_CHECK(split_card_pair_id("CARDA:CARDB") == (std::pair<std::string, std::string>{ "CARDA", "CARDB" }));
}

GN_TEST("builds the canonical pair id in ascending order and refuses a self pair") {
	GN_CHECK_EQ(canonical_card_pair_id(" CARDB ", "CARDA"), std::string("CARDA:CARDB"));
	GN_CHECK_THROWS_WITH(canonical_card_pair_id("CARDA", " CARDA"), std::invalid_argument, "distinct");
}

GN_TEST("normalizes a question and refuses empty, duplicate or unknown targets") {
	const auto parsed = parse_generated_question(question());
	GN_CHECK_EQ(parsed.question, std::string("Which judgment applies here?"));
	GN_CHECK(parsed.targets == (std::vector<QuestionTarget>{ { "card", "CARD1" } }));

	auto empty = question();
	empty.targets.clear();
	GN_CHECK_THROWS_WITH(parse_generated_question(empty), gn::domain::ValidationError, "at least one target");
	auto duplicate = question();
	duplicate.targets.push_back({ "card", "CARD1" });
	GN_CHECK_THROWS_WITH(parse_generated_question(duplicate), gn::domain::ValidationError, "unique");
	auto unknown = question();
	unknown.targets = { { "person", "x" } };
	GN_CHECK_THROWS(parse_generated_question(unknown));
	auto bad_gap = question();
	bad_gap.gap_kind = "vibes";
	GN_CHECK_THROWS(parse_generated_question(bad_gap));
	GN_CHECK(is_dedupe_target_kind("card-pair"));
	GN_CHECK(!is_dedupe_target_kind("card-context"));
}

GN_TEST("validates the generated question JSON with the same issues as the strict zod schema") {
	const auto ok = parse_generated_question_output(gn::json::parse(
		R"({"question":" Q? ","context":"C","category":"review","domain":"work","visibility":"public","gapKind":"curation","targets":[{"kind":"card","id":"X"}]})"));
	GN_CHECK_EQ(ok.question, std::string("Q?"));
	GN_CHECK(ok.targets == (std::vector<QuestionTarget>{ { "card", "X" } }));
	try {
		(void)parse_generated_question_output(gn::json::parse(
			R"({"question":"Q","context":"C","category":"review","domain":"office","visibility":"public","gapKind":"curation","targets":[],"extra":1})"));
		throw gn::test::Failure("expected a schema error");
	} catch (const gn::distill::SchemaError& error) {
		GN_CHECK(issue_codes(error) == (std::vector<std::string>{ "domain:invalid_value", "targets:too_small", ":unrecognized_keys" }));
	}
}

GN_TEST("validates the shaped answer and defaults its tags") {
	const auto shaped = parse_shaped_answer(gn::json::parse(R"({"situation":"S","judgment":"J","rationale":"R"})"));
	GN_CHECK(shaped.tags.empty());
	GN_CHECK_THROWS(parse_shaped_answer(gn::json::parse(R"({"situation":"S","judgment":"J","rationale":"R","extra":true})")));
	GN_CHECK_THROWS(parse_shaped_answer(gn::json::parse(R"({"situation":"","judgment":"J","rationale":"R"})")));
}

GN_TEST_MAIN()
