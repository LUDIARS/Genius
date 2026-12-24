// Domain: judgment-outcome
#pragma once
//C-3 followup_due_window(now, delay_days, window_days): delay + window 日前から delay 日前までの判断が対象
//(src/contracts/followup-window.contract.ts の C++ 版)
#include <cstdint>

#include "augur/contract_runtime.hpp"
#include "outcome/followup_window.hpp"

namespace contracts {

inline const auto followup_due_window_checks = augur::post_only([](const gn::outcome::FollowupWindow& result, std::int64_t now, std::int64_t delay_days, std::int64_t window_days) -> augur::Verdict {
	constexpr std::int64_t day = 24LL * 60 * 60 * 1'000;
	if (result.decided_to != now - delay_days * day) return augur::fail("decidedTo must be delay days before now");
	if (result.decided_from != result.decided_to - window_days * day) return augur::fail("decidedFrom must be window days before decidedTo");
	return augur::pass();
});

}
