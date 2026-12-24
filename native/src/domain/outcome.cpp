// Domain: judgment-outcome
#include "domain/outcome.hpp"

#include <algorithm>

#include "domain/validation_error.hpp"
#include "augur/contract_runtime.hpp" /* augur-inject:import:9c2a1503 */
#include "../contracts/card_outcome.contract.hpp" /* augur-inject:contract-predicate:f58a93dd */

namespace gn::domain {
namespace {

template <std::size_t N>
const std::string& in_vocabulary(const std::string& value, const std::array<std::string_view, N>& vocabulary, const char* field) {
	//値は DB の中身なので文面に載せない (語彙の外であることだけを言う)
	if (std::find(vocabulary.begin(), vocabulary.end(), value) == vocabulary.end()) {
		throw ValidationError(std::string("card outcome ") + field + " is outside the vocabulary");
	}
	return value;
}

}

std::optional<CardOutcome> to_card_outcome(const std::optional<CardOutcomeRow>& row) { return ::augur::invoke_observed(::augur::ContractSpec{"C-1", "27780759", "src/domain/outcome.cpp:22"}, contracts::to_card_outcome_checks, [&]() -> std::optional<CardOutcome> { /* augur-inject:contract-wrap:27780759 */
	if (!row) return std::nullopt;
	return CardOutcome{
		row->card_id,
		row->adopted_decision,
		row->actual_result,
		in_vocabulary(row->verdict, OUTCOME_VERDICTS, "verdict"),
		row->recorded_by,
		in_vocabulary(row->recorded_via, OUTCOME_RECORDED_VIA, "recordedVia"),
		row->recorded_at,
	};
}, row); /* augur-inject:contract-end:27780759 */ }

}
