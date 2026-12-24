// Domain: judgment-outcome
//@implements SPEC-GENIUS-OUTCOME-LIFELOG
#include "outcome/proposal_message.hpp"

#include <array>
#include <cmath>
#include <utility>

#include "text/js_number.hpp"
#include "text/js_string.hpp"

namespace gn::outcome {
namespace {

std::string kind_label(const std::string& kind) {
	static constexpr std::array<std::pair<std::string_view, std::string_view>, 21> LABELS{ {
		{ "git_commit", "コミット" },
		{ "claude_code_prompt", "Claude Code への依頼" },
		{ "codex_prompt", "Codex への依頼" },
		{ "gemini_prompt", "Gemini への依頼" },
		{ "task_created", "タスク作成" },
		{ "task_done", "タスク完了" },
		{ "task_updated", "タスク変更" },
		{ "task", "タスク" },
		{ "discord_message", "Discord の発言" },
		{ "discord_presence", "Discord の在席" },
		{ "discord_voice", "Discord の通話" },
		{ "discord_reaction", "Discord の反応" },
		{ "work_time", "作業時間" },
		{ "app", "アプリ" },
		{ "game", "ゲーム" },
		{ "browsing", "閲覧" },
		{ "server_event", "サーバの出来事" },
		{ "location", "場所" },
		{ "meal", "食事" },
		{ "trend_work_hours", "作業時間の傾向" },
		{ "trend_gps_walking", "歩いた時間の傾向" },
	} };
	for (const auto& [key, label] : LABELS) {
		if (key == kind) return std::string(label);
	}
	//Memoria が後から足した種類。名前をそのまま外へ出さない
	return "そのほか";
}

//YYYY-MM-DD → MM/DD
std::string short_date(const std::string& date) { return date.size() == 10 ? date.substr(5, 2) + "/" + date.substr(8, 2) : date; }

}

std::string format_outcome_proposal_text(const domain::OutcomeProposal& proposal) {
	std::string evidence;
	for (const domain::OutcomeEvidenceSummary& item : domain::summarize_outcome_evidence(proposal.evidence)) {
		if (!evidence.empty()) evidence += "、";
		evidence += kind_label(item.kind) + " " + std::to_string(item.count) + " 件 (" + short_date(item.first_date);
		if (item.last_date != item.first_date) evidence += "〜" + short_date(item.last_date);
		evidence += ")";
	}
	return "案: " + std::string(proposal.verdict == "match" ? "一致" : "不一致") + " (確からしさ "
		+ text::js_number_to_string(std::round(proposal.confidence * 100) / 100) + ")\n"
		"根拠: " + evidence + "\n"
		"案のとおりなら「確定」、案を捨てるなら「却下」とだけ返信してください。";
}

std::optional<std::string> parse_outcome_proposal_reply(std::string_view text) {
	const std::string trimmed = text::js_trim(text);
	if (trimmed == "確定") return "confirm";
	if (trimmed == "却下") return "reject";
	return std::nullopt;
}

}
