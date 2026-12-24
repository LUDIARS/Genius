// Domain: cards-store
#pragma once
//カードの入力の検証 (src/domain/card.ts の zod スキーマの移植)
//  文字列は JS の trim を通してから長さ (UTF-16 の単位) を見て、整えた値を返す。不正は ValidationError
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "domain/card.hpp"

namespace gn::domain {

std::string parse_domain(std::string_view value);			//domainSchema
std::string parse_visibility(std::string_view value);		//visibilitySchema
std::string parse_card_text(std::string_view value, std::string_view field);	//cardTextSchema
std::string parse_card_tag(std::string_view value);			//cardTagSchema
std::vector<std::string> parse_card_tags(const std::vector<std::string>& tags);	//cardTagsSchema
std::string parse_decision_author(std::string_view value);	//decisionAuthorSchema
std::string parse_card_change_origin(std::string_view value);	//cardChangeOriginSchema
std::string parse_discard_reason(std::string_view value);	//discardReasonSchema

//distilledCardSchema。category は形だけを見る (categoryNameSchema)、confidence は 0〜1 の有限値
DistilledCard parse_distilled_card(const DistilledCard& input);

}
