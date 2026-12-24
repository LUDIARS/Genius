// Domain: judgment-outcome
#include "outcome/outcome_stats.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>

#include "domain/outcome.hpp"
#include "domain/seat.hpp"
#include "domain/validation_error.hpp"
#include "augur/contract_runtime.hpp" /* augur-inject:import:d4988113 */
#include "../contracts/outcome_stats.contract.hpp" /* augur-inject:contract-predicate:d960c800 */

namespace gn::outcome {
namespace {

OutcomeTally tally(std::int64_t match, std::int64_t mismatch) {
	const std::int64_t total = match + mismatch;
	return { total, match, mismatch, total == 0 ? std::nullopt : std::optional<double>(static_cast<double>(match) / static_cast<double>(total)) };
}

//席の定義順の位置。未分類 (null) は最後
std::size_t seat_order(const std::optional<std::string>& seat) {
	if (!seat) return domain::JUDGMENT_SEATS.size();
	const auto it = std::find(domain::JUDGMENT_SEATS.begin(), domain::JUDGMENT_SEATS.end(), *seat);
	if (it == domain::JUDGMENT_SEATS.end()) throw domain::ValidationError("outcome stats seat is outside the vocabulary");
	return static_cast<std::size_t>(it - domain::JUDGMENT_SEATS.begin());
}

bool is_match(const std::string& verdict) {
	if (std::find(domain::OUTCOME_VERDICTS.begin(), domain::OUTCOME_VERDICTS.end(), verdict) == domain::OUTCOME_VERDICTS.end()) {
		throw domain::ValidationError("outcome stats verdict is outside the vocabulary");
	}
	return verdict == "match";
}

}

OutcomeStats summarize_outcome_stats(const std::vector<OutcomeStatRow>& rows, const OutcomeStatsQuery& query) { return ::augur::invoke_observed(::augur::ContractSpec{"C-4", "f24d602f", "src/outcome/outcome_stats.cpp:38"}, contracts::summarize_outcome_stats_checks, [&]() -> OutcomeStats { /* augur-inject:contract-wrap:f24d602f */
	struct Counts {
		std::int64_t match = 0;
		std::int64_t mismatch = 0;
	};
	//key は席の定義順の位置 (未分類は最後) なので、map の並びがそのまま内訳の並びになる
	std::map<std::size_t, std::pair<std::optional<std::string>, Counts>> counts;
	for (const OutcomeStatRow& row : rows) {
		const std::size_t order = seat_order(row.seat);
		if (query.seat && row.seat != query.seat) continue;
		auto& entry = counts.try_emplace(order, row.seat, Counts{}).first->second.second;
		if (is_match(row.verdict)) entry.match += row.count;
		else entry.mismatch += row.count;
	}

	OutcomeStats stats;
	std::int64_t match = 0;
	std::int64_t mismatch = 0;
	for (const auto& [order, entry] : counts) {
		OutcomeSeatTally seat_tally;
		static_cast<OutcomeTally&>(seat_tally) = tally(entry.second.match, entry.second.mismatch);
		seat_tally.seat = entry.first;
		stats.by_seat.push_back(std::move(seat_tally));
		match += entry.second.match;
		mismatch += entry.second.mismatch;
	}
	static_cast<OutcomeTally&>(stats) = tally(match, mismatch);
	stats.seat = query.seat;
	stats.from = query.from;
	stats.to = query.to;
	return stats;
}, rows, query); /* augur-inject:contract-end:f24d602f */ }

}
