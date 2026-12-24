// Domain: elegantia-route
#pragma once
//C-9 to_elegantia_antipattern(card): 本文は card id (genius:card:<id>) に結び付き、カードの取り込みの source_ref を載せず、
//augur の指標を持たない (src/contracts/antipattern-payload.contract.ts の C++ 版。augur は型の上で常に null)
#include <string>

#include "augur/contract_runtime.hpp"
#include "elegantia/antipattern_payload.hpp"
#include "json/stringify.hpp"

namespace contracts {

inline const auto to_elegantia_antipattern_checks = augur::post_only([](const gn::elegantia::ElegantiaAntipatternInput& result, const gn::domain::CloneCard& card) -> augur::Verdict {
	if (result.source_ref != "genius:card:" + card.id) return augur::fail("sourceRef must be genius:card:<card id>");
	if (gn::json::stringify(gn::elegantia::antipattern_payload_json(result)).find(card.source_ref) != std::string::npos) {
		return augur::fail("the payload must not carry the card's ingest sourceRef");
	}
	return augur::pass();
});

}
