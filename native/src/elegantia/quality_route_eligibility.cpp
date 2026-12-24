// Domain: elegantia-route
//@implements SPEC-GENIUS-ELEGANTIA-ROUTE
#include "elegantia/quality_route_eligibility.hpp"
#include "augur/contract_runtime.hpp" /* augur-inject:import:c4774f05 */
#include "../contracts/quality_route_eligibility.contract.hpp" /* augur-inject:contract-predicate:147e535e */

namespace gn::elegantia {

bool quality_route_eligible(const domain::CloneCard& card) { return ::augur::invoke_observed(::augur::ContractSpec{"C-10", "90be0cfe", "src/elegantia/quality_route_eligibility.cpp:7"}, contracts::quality_route_eligible_checks, [&]() -> bool { /* augur-inject:contract-wrap:90be0cfe */
	return card.visibility == "public" && !card.superseded_by && !card.retired_at && !card.discarded_at;
}, card); /* augur-inject:contract-end:90be0cfe */ }

}
