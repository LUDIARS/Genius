// Domain: cards-store
//domain/card_schema のテスト (TS の distilledCardSchema などの境界)
#include <limits>
#include <string>
#include <vector>

#include "check.hpp"
#include "domain/card_schema.hpp"
#include "domain/category_schema.hpp"
#include "domain/validation_error.hpp"

using namespace gn::domain;

namespace {

DistilledCard valid() {
	DistilledCard card;
	card.domain = "work";
	card.visibility = "public";
	card.situation = " s ";
	card.judgment = "j";
	card.rationale = "r";
	card.tags = { " a " };
	card.confidence = 0.5;
	return card;
}

}

GN_TEST("normalizes a distilled card and keeps the category shape check only") {
	auto card = valid();
	card.category = "  unknown-but-well-formed  ";
	const auto parsed = parse_distilled_card(card);
	GN_CHECK_EQ(parsed.situation, std::string("s"));
	GN_CHECK(parsed.tags == std::vector<std::string>{ "a" });
	GN_CHECK(parsed.category == std::optional<std::string>("unknown-but-well-formed"));
}

GN_TEST("rejects out-of-vocabulary values and out-of-range numbers at the boundary") {
	auto card = valid();
	card.domain = "Work";	//enum は trim も大文字小文字の読み替えもしない
	GN_CHECK_THROWS_WITH(parse_distilled_card(card), ValidationError, "domain");
	card = valid();
	card.confidence = 1.0000001;
	GN_CHECK_THROWS_WITH(parse_distilled_card(card), ValidationError, "confidence");
	card.confidence = std::numeric_limits<double>::quiet_NaN();
	GN_CHECK_THROWS_WITH(parse_distilled_card(card), ValidationError, "confidence");
	card = valid();
	card.confidence = 0;
	GN_CHECK_EQ(parse_distilled_card(card).confidence, 0.0);
	card.confidence = 1;
	GN_CHECK_EQ(parse_distilled_card(card).confidence, 1.0);
}

GN_TEST("limits tags to 32 items of 128 characters") {
	auto card = valid();
	card.tags = std::vector<std::string>(32, "t");
	GN_CHECK_EQ(parse_distilled_card(card).tags.size(), std::size_t{ 32 });
	card.tags.push_back("t");
	GN_CHECK_THROWS_WITH(parse_distilled_card(card), ValidationError, "at most 32 items");
	card.tags = { std::string(128, 'x') };
	GN_CHECK_EQ(parse_distilled_card(card).tags[0].size(), std::size_t{ 128 });
	card.tags = { std::string(129, 'x') };
	GN_CHECK_THROWS_WITH(parse_distilled_card(card), ValidationError, "tag must be at most 128");
	card.tags = { "　" };
	GN_CHECK_THROWS_WITH(parse_distilled_card(card), ValidationError, "tag must not be empty");
}

GN_TEST("validates decision authors, origins and category descriptions") {
	GN_CHECK_EQ(parse_decision_author(" 12345 "), std::string("12345"));
	GN_CHECK_THROWS(parse_decision_author(std::string(65, '1')));
	GN_CHECK_EQ(parse_card_change_origin("cli"), std::string("cli"));
	GN_CHECK_THROWS_WITH(parse_category_description(std::string(501, 'x')), ValidationError, "at most 500");
}

GN_TEST_MAIN()
