// Domain: judgment-outcome
#pragma once
//「結果は?」の投稿文 (src/outcome/followup-message.ts、spec/feature/judgment-outcome.md §3.2)
//  載せるのはカード id と、public カードなら judgment の抜粋だけ。situation / rationale / source_ref / 絶対パスは載せない
//  (補完質問と同じ非転記ルール)。sensitive カードは judgment も載せず、WebUI で本文を確認してもらう
#include <cstdint>
#include <string>

#include "domain/card.hpp"

namespace gn::outcome {

std::string format_outcome_followup_text(const domain::CloneCard& card, std::int64_t delay_days);

}
