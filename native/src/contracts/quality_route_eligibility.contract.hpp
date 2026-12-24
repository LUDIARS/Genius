// Domain: elegantia-route
#pragma once
//C-10 quality_route_eligible(card): 判定・送信するのは public で有効なカードだけ。sensitive / supersede / retire / discard 済みは乗せない
//(src/contracts/quality-route-eligibility.contract.ts の C++ 版)
#include "augur/contract_runtime.hpp"
#include "domain/card.hpp"

namespace contracts {

inline const auto quality_route_eligible_checks = augur::post_only([](bool result, const gn::domain::CloneCard& card) -> augur::Verdict {
	const bool expected = card.visibility == "public" && !card.superseded_by && !card.retired_at && !card.discarded_at;
	return result == expected ? augur::pass() : augur::fail("eligible must equal public && active");
});

}
