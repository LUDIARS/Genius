// Domain: judgment-outcome
#pragma once
//C-6 plan_seat_decision(proposal, decision): 決まっていない提案だけを決め、reject は席を付けず、confirm は上書きか提案の席を付ける
//(src/contracts/seat-decision.contract.ts の C++ 版)
#include <expected>
#include <optional>
#include <string>

#include "augur/contract_runtime.hpp"
#include "seats/seat_decision.hpp"

namespace contracts {

inline const auto plan_seat_decision_checks = augur::post_only([](const std::expected<gn::seats::SeatDecisionPlan, std::string>& result, const gn::domain::SeatProposal& proposal, const gn::domain::SeatDecision& decision) -> augur::Verdict {
	if (proposal.status != "proposed") return result ? augur::fail("a decided proposal must not be decided again") : augur::pass();
	if (!result) return augur::fail("a pending proposal must be decidable");
	if (decision.action == "reject") {
		return result->status == "rejected" && !result->card_seat ? augur::pass() : augur::fail("reject must not tag the card");
	}
	const std::optional<std::string> expected = decision.seat ? *decision.seat : proposal.proposed_seat;
	return result->status == "confirmed" && result->card_seat == expected ? augur::pass() : augur::fail("confirm must tag the overriding or the proposed seat");
});

}
