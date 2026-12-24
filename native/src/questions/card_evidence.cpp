// Domain: active-questioning
#include "questions/card_evidence.hpp"

namespace gn::questions {

json::Value public_card_evidence(const domain::CloneCard& card) {
	json::Value evidence = json::Value::object();
	evidence.set("id", json::Value(card.id));
	evidence.set("domain", json::Value(card.domain));
	evidence.set("visibility", json::Value(card.visibility));
	evidence.set("category", card.category ? json::Value(*card.category) : json::Value());
	evidence.set("situation", json::Value(card.situation));
	evidence.set("judgment", json::Value(card.judgment));
	evidence.set("rationale", json::Value(card.rationale));
	json::Value::Array tags;
	for (const auto& tag : card.tags) tags.emplace_back(tag);
	evidence.set("tags", json::Value(std::move(tags)));
	evidence.set("confidence", json::Value(card.confidence));
	return evidence;
}

}
