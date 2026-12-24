// Domain: judgment-outcome
#pragma once
//C-2 parse_outcome_reply(text, card_judgment): 不一致は mismatch、一致は match、それ以外 (と結果が空) は推測せずに断る
//(src/contracts/outcome-reply.contract.ts の C++ 版)
#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

#include "augur/contract_runtime.hpp"
#include "outcome/outcome_reply.hpp"
#include "text/js_string.hpp"

namespace contracts {
namespace outcome_reply_detail {

//text.split(/\r?\n/).map(trim).find(非空)
inline std::string first_line(std::string_view text) {
	std::size_t start = 0;
	while (start <= text.size()) {
		std::size_t end = text.find('\n', start);
		if (end == std::string_view::npos) end = text.size();
		std::string trimmed = gn::text::js_trim(text.substr(start, end - start));
		if (!trimmed.empty()) return trimmed;
		start = end + 1;
	}
	return {};
}

inline bool starts_ci(std::string_view s, std::string_view word) {
	if (s.size() < word.size()) return false;
	for (std::size_t i = 0; i < word.size(); ++i) {
		const char c = (s[i] >= 'A' && s[i] <= 'Z') ? static_cast<char>(s[i] - 'A' + 'a') : s[i];
		if (c != word[i]) return false;
	}
	return true;
}

}

inline const auto parse_outcome_reply_checks = augur::post_only([](const std::expected<gn::outcome::OutcomeReply, std::string>& result, std::string_view text, std::string_view) -> augur::Verdict {
	using outcome_reply_detail::starts_ci;
	const std::string first = outcome_reply_detail::first_line(text);
	const char* expected = (first.starts_with("不一致") || starts_ci(first, "mismatch")) ? "mismatch"
		: (first.starts_with("一致") || starts_ci(first, "match")) ? "match" : nullptr;
	if (!result) return augur::pass();
	if (expected == nullptr) return augur::fail("a reply without 一致/不一致 must be refused");
	if (result->verdict != expected) return augur::fail("expected " + std::string(expected) + ", got " + result->verdict);
	if (gn::text::js_trim(result->actual_result).empty() || gn::text::js_trim(result->adopted_decision).empty()) {
		return augur::fail("an accepted reply must carry a result and an adopted decision");
	}
	return augur::pass();
});

}
