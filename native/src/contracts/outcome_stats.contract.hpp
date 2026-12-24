// Domain: judgment-outcome
#pragma once
//C-4 summarize_outcome_stats(rows, query): 合計が合い、記入 0 件の一致率は null、席の絞り込みはその席だけを残す
//(src/contracts/outcome-stats.contract.ts の C++ 版)
#include <cstdint>
#include <vector>

#include "augur/contract_runtime.hpp"
#include "outcome/outcome_stats.hpp"

namespace contracts {
namespace outcome_stats_detail {

inline bool consistent(const gn::outcome::OutcomeTally& tally) {
	if (tally.total != tally.match + tally.mismatch) return false;
	if (tally.total == 0) return !tally.match_rate.has_value();
	return tally.match_rate == static_cast<double>(tally.match) / static_cast<double>(tally.total);
}

}

inline const auto summarize_outcome_stats_checks = augur::post_only([](const gn::outcome::OutcomeStats& result, const std::vector<gn::outcome::OutcomeStatRow>&, const gn::outcome::OutcomeStatsQuery& query) -> augur::Verdict {
	using outcome_stats_detail::consistent;
	if (!consistent(result)) return augur::fail("overall tally is inconsistent");
	std::int64_t sum = 0;
	for (const auto& entry : result.by_seat) {
		if (!consistent(entry)) return augur::fail("a per-seat tally is inconsistent");
		if (query.seat && entry.seat != query.seat) return augur::fail("a seat filter must keep only that seat");
		sum += entry.total;
	}
	if (sum != result.total) return augur::fail("per-seat totals must add up to the overall total");
	return augur::pass();
});

}
