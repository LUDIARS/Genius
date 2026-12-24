// Domain: judgment-outcome
#pragma once
//C-5 to_proposed_seat(label): none は席なしの提案、席のラベルはその席の提案 (語彙の外は返す前に投げる)
//(src/contracts/seat-label.contract.ts の C++ 版)
#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

#include "augur/contract_runtime.hpp"
#include "domain/seat.hpp"

namespace contracts {

inline const auto to_proposed_seat_checks = augur::post_only([](const std::optional<std::string>& result, std::string_view label) -> augur::Verdict {
	if (label == "none") return result ? augur::fail("none must propose no seat") : augur::pass();
	const bool known = std::find(gn::domain::JUDGMENT_SEATS.begin(), gn::domain::JUDGMENT_SEATS.end(), label) != gn::domain::JUDGMENT_SEATS.end();
	if (!known || !result || *result != label) return augur::fail("a seat label must propose that seat");
	return augur::pass();
});

}
