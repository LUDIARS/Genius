// Domain: judgment-outcome
#pragma once
//「結果は?」の配信に添える案の欄と、案への返信の読み方 (spec/feature/outcome-lifelog.md §6.2)
//  投稿に出すのは verdict・確からしさ・根拠の種類ごとの件数と期間だけ。案の文 (採用した判断・実際の結果) と行動ログの中身は出さない
#include <optional>
#include <string>
#include <string_view>

#include "domain/outcome_proposal.hpp"

namespace gn::outcome {

//"案: 一致 (確からしさ 0.8)\n根拠: コミット 3 件 (12/02〜12/05)、…\n…「確定」…「却下」…"
std::string format_outcome_proposal_text(const domain::OutcomeProposal& proposal);

//返信の全体が「確定」(confirm) か「却下」(reject) なら、その action。それ以外は nullopt (今の書式として読む)
std::optional<std::string> parse_outcome_proposal_reply(std::string_view text);

}
