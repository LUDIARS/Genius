// Domain: judgment-outcome
//@implements SPEC-GENIUS-OUTCOME-FOLLOWUP
#include "outcome/followup_message.hpp"

#include <cstddef>

#include "text/js_string.hpp"
#include "augur/contract_runtime.hpp" /* augur-inject:import:d50af9f6 */
#include "../contracts/followup_message.contract.hpp" /* augur-inject:contract-predicate:21444404 */

namespace gn::outcome {
namespace {

//判断の抜粋の上限 (UTF-16 の符号単位)。Concordia の 2000 文字上限に対して説明行の余白を残す
constexpr std::size_t MAX_JUDGMENT_EXCERPT = 600;

std::string excerpt(const std::string& text) {
	const std::string flattened = text::js_trim(text::js_collapse_spaces(text));
	if (text::utf16_length(flattened) <= MAX_JUDGMENT_EXCERPT) return flattened;
	return text::js_slice_utf16(flattened, MAX_JUDGMENT_EXCERPT - 1) + "…";
}

}

std::string format_outcome_followup_text(const domain::CloneCard& card, std::int64_t delay_days) { return ::augur::invoke_observed(::augur::ContractSpec{"C-7", "88071606", "src/outcome/followup_message.cpp:23"}, contracts::format_outcome_followup_text_checks, [&]() -> std::string { /* augur-inject:contract-wrap:88071606 */
	const std::string judgment_line = card.visibility == "public"
		? "判断: " + excerpt(card.judgment)
		: std::string("判断: (sensitive のため本文は WebUI で確認してください)");
	return "[genius] 結果は? — 判断から " + std::to_string(delay_days) + " 日経ちました\n"
		"カード: " + card.id + "\n"
		+ judgment_line + "\n"
		"この投稿へ返信すると outcome として記録します。\n"
		"1 行目に「一致」か「不一致」、続けて実際の結果を書いてください。\n"
		"カードと違う判断を採った場合は「採用: …」の行を足してください。";
}, card, delay_days); /* augur-inject:contract-end:88071606 */ }

}
