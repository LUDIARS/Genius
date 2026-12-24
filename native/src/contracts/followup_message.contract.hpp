// Domain: judgment-outcome
#pragma once
//C-7 format_outcome_followup_text(card, delay_days): 投稿はカードを名指すが situation・rationale・source_ref を載せず、
//sensitive カードは judgment も載せない (src/contracts/followup-message.contract.ts の C++ 版)
#include <cstdint>
#include <string>

#include "augur/contract_runtime.hpp"
#include "domain/card.hpp"
#include "text/js_string.hpp"

namespace contracts {

inline const auto format_outcome_followup_text_checks = augur::post_only([](const std::string& result, const gn::domain::CloneCard& card, std::int64_t) -> augur::Verdict {
	//短すぎる値は偶然の一致があるので見ない (TS 版と同じく UTF-16 で 8 単位以上)
	const auto posted = [&](const std::string& value) { return gn::text::utf16_length(value) >= 8 && result.find(value) != std::string::npos; };
	if (result.find(card.id) == std::string::npos) return augur::fail("the follow-up must name the card");
	if (posted(card.situation)) return augur::fail("situation must not be posted");
	if (posted(card.rationale)) return augur::fail("rationale must not be posted");
	if (posted(card.source_ref)) return augur::fail("sourceRef must not be posted");
	if (card.visibility != "public" && posted(card.judgment)) return augur::fail("a sensitive judgment must not be posted");
	return augur::pass();
});

}
