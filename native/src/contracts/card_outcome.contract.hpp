// Domain: judgment-outcome
#pragma once
//C-1 to_card_outcome(row): 行が無い既存カードは null、行は card id と統制語彙の verdict を保つ
//(src/contracts/card-outcome.contract.ts の C++ 版)
#include <optional>

#include "augur/contract_runtime.hpp"
#include "domain/outcome.hpp"

namespace contracts {

inline const auto to_card_outcome_checks = augur::post_only([](const std::optional<gn::domain::CardOutcome>& result, const std::optional<gn::domain::CardOutcomeRow>& row) -> augur::Verdict {
	if (!row) return result ? augur::fail("a missing row must read as null") : augur::pass();
	if (!result) return augur::fail("a stored row must not read as null");
	if (result->card_id != row->card_id) return augur::fail("the outcome must keep its card id");
	if (result->verdict != "match" && result->verdict != "mismatch") return augur::fail("verdict outside the vocabulary");
	return augur::pass();
});

}
