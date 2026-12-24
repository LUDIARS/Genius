// Domain: judgment-outcome
#include "outcome/outcome_reply.hpp"

#include <cstddef>
#include <optional>
#include <vector>

#include "domain/outcome.hpp"
#include "text/code_points.hpp"
#include "text/js_string.hpp"
#include "augur/contract_runtime.hpp" /* augur-inject:import:0853acd0 */
#include "../contracts/outcome_reply.contract.hpp" /* augur-inject:contract-predicate:352c0430 */

namespace gn::outcome {
namespace {

//[\s:：、,。.!！-] (MISMATCH_PATTERN / MATCH_PATTERN の先読みと LEADING_SEPARATORS の文字)
bool is_separator(std::uint32_t cp) {
	switch (cp) {
	case ':': case 0xFF1A: case 0x3001: case ',': case 0x3002: case '.': case '!': case 0xFF01: case '-':
		return true;
	default:
		return text::is_js_space(cp);
	}
}

//ASCII だけの大文字小文字を無視した前方一致 (u フラグ無しの /i は ASCII 以外を ASCII に畳まない)
bool starts_with_ascii_ci(std::string_view s, std::string_view prefix) {
	if (s.size() < prefix.size()) return false;
	for (std::size_t i = 0; i < prefix.size(); ++i) {
		char c = s[i];
		if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
		if (c != prefix[i]) return false;
	}
	return true;
}

//  /^(?:<word>)(?=$|[\s:：、,。.!！-])/i に一致すれば一致した長さ
std::optional<std::size_t> head_length(std::string_view line, std::string_view japanese, std::string_view english) {
	for (const std::string_view word : { japanese, english }) {
		const bool matched = word == japanese ? line.starts_with(word) : starts_with_ascii_ci(line, word);
		if (!matched) continue;
		if (line.size() == word.size() || is_separator(text::next_code_point(line, word.size()).value)) return word.size();
	}
	return std::nullopt;
}

std::string_view skip_separators(std::string_view s) {
	std::size_t i = 0;
	while (i < s.size()) {
		const text::CodePoint cp = text::next_code_point(s, i);
		if (!is_separator(cp.value)) break;
		i += cp.length;
	}
	return s.substr(i);
}

std::string_view skip_spaces(std::string_view s) {
	std::size_t i = 0;
	while (i < s.size()) {
		const text::CodePoint cp = text::next_code_point(s, i);
		if (!text::is_js_space(cp.value)) break;
		i += cp.length;
	}
	return s.substr(i);
}

//  /^採用\s*[:：]\s*/ に一致すれば、その後ろ
std::optional<std::string_view> adopted_value(std::string_view line) {
	constexpr std::string_view label = "採用";
	if (!line.starts_with(label)) return std::nullopt;
	std::string_view rest = skip_spaces(line.substr(label.size()));
	if (rest.starts_with(":")) rest.remove_prefix(1);
	else if (rest.starts_with("：")) rest.remove_prefix(std::string_view("：").size());
	else return std::nullopt;
	return skip_spaces(rest);
}

//text.split(/\r?\n/).map(trim).filter(非空)
std::vector<std::string> non_empty_lines(std::string_view text) {
	std::vector<std::string> lines;
	std::size_t start = 0;
	while (start <= text.size()) {
		std::size_t end = text.find('\n', start);
		if (end == std::string_view::npos) end = text.size();
		std::string_view line = text.substr(start, end - start);
		if (end < text.size() && line.ends_with('\r')) line.remove_suffix(1);
		std::string trimmed = text::js_trim(line);
		if (!trimmed.empty()) lines.push_back(std::move(trimmed));
		start = end + 1;
	}
	return lines;
}

}

std::expected<OutcomeReply, std::string> parse_outcome_reply(std::string_view text, std::string_view card_judgment) { return ::augur::invoke_observed(::augur::ContractSpec{"C-2", "6ac57140", "src/outcome/outcome_reply.cpp:95"}, contracts::parse_outcome_reply_checks, [&]() -> std::expected<OutcomeReply, std::string> { /* augur-inject:contract-wrap:6ac57140 */
	const std::vector<std::string> lines = non_empty_lines(text);
	if (lines.empty()) return std::unexpected("empty reply");
	const std::string& first = lines.front();

	//「不一致」は「一致」を含むので、必ず mismatch 側を先に見る
	const std::optional<std::size_t> mismatch = head_length(first, "不一致", "mismatch");
	const std::optional<std::size_t> match = mismatch ? std::nullopt : head_length(first, "一致", "match");
	if (!mismatch && !match) return std::unexpected("the first line must start with 一致 or 不一致");

	std::optional<std::string> adopted;
	std::vector<std::string_view> result_lines;
	const std::string_view first_rest = skip_separators(std::string_view(first).substr(mismatch ? *mismatch : *match));
	if (!first_rest.empty()) result_lines.push_back(first_rest);
	for (std::size_t i = 1; i < lines.size(); ++i) {
		if (const auto value = adopted_value(lines[i])) {
			std::string trimmed = text::js_trim(*value);
			if (!trimmed.empty()) adopted = std::move(trimmed);
			continue;
		}
		result_lines.push_back(lines[i]);
	}

	std::string joined;
	for (std::size_t i = 0; i < result_lines.size(); ++i) {
		if (i > 0) joined += '\n';
		joined += result_lines[i];
	}
	const std::string actual_result = text::js_trim(joined);
	if (actual_result.empty()) return std::unexpected("the actual result is missing");
	const std::string adopted_decision = text::js_trim(adopted ? std::string_view(*adopted) : card_judgment);
	if (adopted_decision.empty()) return std::unexpected("the adopted decision is missing");
	if (text::utf16_length(actual_result) > domain::MAX_OUTCOME_TEXT_LENGTH || text::utf16_length(adopted_decision) > domain::MAX_OUTCOME_TEXT_LENGTH) {
		return std::unexpected("outcome text exceeds " + std::to_string(domain::MAX_OUTCOME_TEXT_LENGTH) + " characters");
	}
	return OutcomeReply{ mismatch ? "mismatch" : "match", adopted_decision, actual_result };
}, text, card_judgment); /* augur-inject:contract-end:6ac57140 */ }

}
