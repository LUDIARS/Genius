// Domain: cards-store
#include "domain/distilled_card_json.hpp"

namespace gn::domain {

json::Value distilled_card_json(const DistilledCard& card) {
	auto out = json::Value::object();
	out.set("domain", card.domain);
	out.set("visibility", card.visibility);
	out.set("category", card.category ? json::Value(*card.category) : json::Value());
	out.set("situation", card.situation);
	out.set("judgment", card.judgment);
	out.set("rationale", card.rationale);
	out.set("tags", json::Value(json::Value::Array(card.tags.begin(), card.tags.end())));
	out.set("confidence", card.confidence);
	return out;
}

}
