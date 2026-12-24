// Domain: judgment-outcome
//test/outcome/outcome-record.test.ts の移植 (W4a は toCardOutcome と summarizeOutcomeStats だけ。migration 011 は
//gn.db.migrate、CardOutcomeService は outcome の repository を移す段で足す)
#include <optional>
#include <string>
#include <vector>

#include "check.hpp"
#include "domain/outcome.hpp"
#include "domain/validation_error.hpp"
#include "outcome/outcome_stats.hpp"

namespace {

using gn::outcome::OutcomeStatRow;
using gn::outcome::summarize_outcome_stats;

const std::vector<OutcomeStatRow> rows = {
	{ "devops", "match", 3 },
	{ "devops", "mismatch", 1 },
	{ std::nullopt, "mismatch", 2 },
	{ "quality", "match", 1 },
};

}

GN_TEST("reads a missing row as null and refuses values outside the vocabulary") {
	GN_CHECK(!gn::domain::to_card_outcome(std::nullopt));
	gn::domain::CardOutcomeRow row{ "c1", "a", "r", "match", "neco", "api", 5 };
	const auto outcome = gn::domain::to_card_outcome(row);
	GN_CHECK(outcome && outcome->card_id == "c1" && outcome->verdict == "match" && outcome->recorded_at == 5);
	row.verdict = "maybe";
	GN_CHECK_THROWS_WITH(gn::domain::to_card_outcome(row), gn::domain::ValidationError, "verdict");
}

GN_TEST("returns per-seat rates in seat order with unseated cards last") {
	const auto stats = summarize_outcome_stats(rows, { std::nullopt, std::nullopt, std::nullopt });
	GN_CHECK(stats.total == 7 && stats.match == 4 && stats.mismatch == 3 && stats.match_rate == 4.0 / 7.0);
	GN_CHECK_EQ(stats.by_seat.size(), std::size_t{ 3 });
	GN_CHECK(stats.by_seat[0].seat == std::optional<std::string>("quality"));
	GN_CHECK(stats.by_seat[1].seat == std::optional<std::string>("devops"));
	GN_CHECK(!stats.by_seat[2].seat);
	GN_CHECK(stats.by_seat[1].total == 4 && stats.by_seat[1].match_rate == 0.75);
}

GN_TEST("narrows to one seat and reports null instead of 0% when nothing is recorded") {
	const auto devops = summarize_outcome_stats(rows, { "devops", 1, 2 });
	GN_CHECK(devops.seat == std::optional<std::string>("devops") && devops.from == 1 && devops.to == 2);
	GN_CHECK(devops.total == 4 && devops.match_rate == 0.75);
	const auto ad = summarize_outcome_stats(rows, { "ad", std::nullopt, std::nullopt });
	GN_CHECK(ad.total == 0 && !ad.match_rate && ad.by_seat.empty());
}

//--- C++ 版で足したもの ---

GN_TEST("refuses a recorded-via or a seat outside the vocabulary") {
	gn::domain::CardOutcomeRow row{ "c1", "a", "r", "match", "neco", "fax", 5 };
	GN_CHECK_THROWS_WITH(gn::domain::to_card_outcome(row), gn::domain::ValidationError, "recordedVia");
	//席の検査は絞り込みの前に行う (TS 版と同じく、絞り込みで外れる行の席も語彙の外なら落とす)
	GN_CHECK_THROWS_WITH(summarize_outcome_stats({ { "ceo", "match", 1 } }, { "devops", std::nullopt, std::nullopt }), gn::domain::ValidationError, "seat");
	GN_CHECK_THROWS_WITH(summarize_outcome_stats({ { "devops", "maybe", 1 } }, { std::nullopt, std::nullopt, std::nullopt }), gn::domain::ValidationError, "verdict");
}

GN_TEST_MAIN()
