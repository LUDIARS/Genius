// Domain: judgment-outcome
//@implements SPEC-GENIUS-OUTCOME-FOLLOWUP
#include "outcome/followup_window.hpp"

#include <stdexcept>
#include "augur/contract_runtime.hpp" /* augur-inject:import:e8a43c9c */
#include "../contracts/followup_window.contract.hpp" /* augur-inject:contract-predicate:6adda222 */

namespace gn::outcome {
namespace {

constexpr std::int64_t DAY_MS = 24LL * 60 * 60 * 1'000;
constexpr std::int64_t MAX_SAFE_INTEGER = 9'007'199'254'740'991;
//日数 × DAY_MS が安全な整数に収まる上限 (JS では日数がこれを超えると誤差が出る。C++ では桁あふれになるので止める)
constexpr std::int64_t MAX_DAYS = MAX_SAFE_INTEGER / DAY_MS;

}

FollowupWindow followup_due_window(std::int64_t now, std::int64_t delay_days, std::int64_t window_days) { return ::augur::invoke_observed(::augur::ContractSpec{"C-3", "ee0311b1", "src/outcome/followup_window.cpp:17"}, contracts::followup_due_window_checks, [&]() -> FollowupWindow { /* augur-inject:contract-wrap:ee0311b1 */
	if (now < 0 || now > MAX_SAFE_INTEGER) throw std::out_of_range("now must be a non-negative integer");
	if (delay_days < 1) throw std::out_of_range("delayDays must be >= 1");
	if (window_days < 1) throw std::out_of_range("windowDays must be >= 1");
	if (delay_days > MAX_DAYS || window_days > MAX_DAYS) throw std::out_of_range("delayDays and windowDays must fit in a safe integer of milliseconds");
	const std::int64_t decided_to = now - delay_days * DAY_MS;
	return { decided_to - window_days * DAY_MS, decided_to };
}, now, delay_days, window_days); /* augur-inject:contract-end:ee0311b1 */ }

}
