// Domain: distillation
#pragma once
//蒸留の LLM が返すカードの検証 (src/distill/distillation-service.ts の buildCardArraySchema / buildMergeSchema)
//  distilledCardSchema の category を統制語彙の enum に置き換えたもの。語彙の外のカテゴリは
//  general へ丸めずに落とす (json-completion が頼み直し、最後は失敗にする)
#include <optional>
#include <string>
#include <vector>

#include "domain/card.hpp"
#include "json/value.hpp"

namespace gn::distill {

//{ cards: [card, ...] }。知らない key は落とす (zod の z.object と同じ)。不正は SchemaError
std::vector<domain::DistilledCard> parse_card_batch(const json::Value& value, const std::vector<std::string>& category_names);

//{ merge: false } | { merge: true, card }
struct MergeDecision {
	bool merge = false;
	std::optional<domain::DistilledCard> card;	//merge のときだけ
};
MergeDecision parse_merge_decision(const json::Value& value, const std::vector<std::string>& category_names);

}
