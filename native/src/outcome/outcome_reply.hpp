// Domain: judgment-outcome
#pragma once
//「結果は?」への返信を outcome に読む (src/outcome/outcome-reply.ts、spec/feature/judgment-outcome.md §3.3)
//  1 行目    一致 / 不一致 (英語の match / mismatch も可)。続けて結果を書いてよい
//  採用: 行  実際に採用した判断 (省略時はカードの judgment を採用したとみなす)
//  その他の行 実際の結果
//読めない返信は outcome にしない (推測で一致・不一致を決めると的中率が汚れる)。読めない理由を unexpected で返す
#include <expected>
#include <string>
#include <string_view>

namespace gn::outcome {

struct OutcomeReply {
	std::string verdict;	//"match" | "mismatch"
	std::string adopted_decision;
	std::string actual_result;

	bool operator==(const OutcomeReply&) const = default;
};

std::expected<OutcomeReply, std::string> parse_outcome_reply(std::string_view text, std::string_view card_judgment);

}
