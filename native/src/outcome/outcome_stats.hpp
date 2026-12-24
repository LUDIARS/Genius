// Domain: judgment-outcome
#pragma once
//席別の一致率 (src/outcome/outcome-stats.ts、spec/feature/judgment-outcome.md §5)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gn::outcome {

//集計 SQL の 1 行 (席 × verdict の件数)。seat = null は席の無いカード
struct OutcomeStatRow {
	std::optional<std::string> seat;
	std::string verdict;
	std::int64_t count = 0;
};

struct OutcomeTally {
	std::int64_t total = 0;
	std::int64_t match = 0;
	std::int64_t mismatch = 0;
	//match / total。記入が 0 件なら null (0% と「まだ無い」を混同しない)
	std::optional<double> match_rate;

	bool operator==(const OutcomeTally&) const = default;
};

struct OutcomeSeatTally : OutcomeTally {
	std::optional<std::string> seat;	//null = 席の確定していないカード

	bool operator==(const OutcomeSeatTally&) const = default;
};

struct OutcomeStatsQuery {
	std::optional<std::string> seat;	//null = 全席
	std::optional<std::int64_t> from;
	std::optional<std::int64_t> to;
};

struct OutcomeStats : OutcomeTally {
	std::optional<std::string> seat;
	std::optional<std::int64_t> from;
	std::optional<std::int64_t> to;
	//席別の内訳 (件数のある席だけ、席の定義順、未分類は最後)
	std::vector<OutcomeSeatTally> by_seat;
};

//query.seat を指定するとその席の行だけを数える (内訳もその席だけになる)。
//席・verdict が統制語彙の外の行は読み替えずに ValidationError を投げる
OutcomeStats summarize_outcome_stats(const std::vector<OutcomeStatRow>& rows, const OutcomeStatsQuery& query);

}
