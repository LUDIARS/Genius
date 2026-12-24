// Domain: judgment-outcome
#include "seats/seat_decision.hpp"
#include "augur/contract_runtime.hpp" /* augur-inject:import:f4464259 */
#include "../contracts/seat_decision.contract.hpp" /* augur-inject:contract-predicate:7f1a4147 */

namespace gn::seats {

std::expected<SeatDecisionPlan, std::string> plan_seat_decision(const domain::SeatProposal& proposal, const domain::SeatDecision& decision) { return ::augur::invoke_observed(::augur::ContractSpec{"C-6", "aebda827", "src/seats/seat_decision.cpp:6"}, contracts::plan_seat_decision_checks, [&]() -> std::expected<SeatDecisionPlan, std::string> { /* augur-inject:contract-wrap:aebda827 */
	if (proposal.status != "proposed") return std::unexpected("proposal for " + proposal.card_id + " is already " + proposal.status);
	if (decision.action == "reject") return SeatDecisionPlan{ "rejected", std::nullopt, std::nullopt };
	const std::optional<std::string> seat = decision.seat ? *decision.seat : proposal.proposed_seat;
	return SeatDecisionPlan{ "confirmed", seat, seat };
}, proposal, decision); /* augur-inject:contract-end:aebda827 */ }

}
