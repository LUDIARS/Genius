// Domain: cards-store
#pragma once
//カード評価 (src/domain/feedback.ts)。統制語彙と上限は migration 008 の CHECK もここを正本にする
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace gn::domain {

inline constexpr std::array<std::string_view, 4> CARD_FEEDBACK_RATINGS = { "great", "good", "poor", "not-in-case" };

inline constexpr std::size_t MAX_FEEDBACK_NOTE_LENGTH = 4'096;
inline constexpr std::size_t MAX_FEEDBACK_SOURCE_LENGTH = 256;

//1 件の評価。note は自由文なので公開の書き出しとカードの DTO には出さない
struct CardFeedbackEntry {
	std::string id;
	std::string card_id;
	std::string rating;	//CARD_FEEDBACK_RATINGS
	std::optional<std::string> query_id;
	std::optional<std::string> source;
	std::optional<std::string> note;
	std::int64_t created_at = 0;

	bool operator==(const CardFeedbackEntry&) const = default;
};

struct RecordCardFeedbackInput {
	std::string rating;	//CARD_FEEDBACK_RATINGS。外れたら repository が ValidationError
	std::optional<std::string> query_id;
	std::optional<std::string> source;
	std::optional<std::string> note;
};

//1 枚のカードの評価の件数
struct CardFeedbackSummary {
	std::int64_t great = 0;
	std::int64_t good = 0;
	std::int64_t poor = 0;
	std::int64_t not_in_case = 0;

	bool operator==(const CardFeedbackSummary&) const = default;
};

//品質として評価された件数 (not-in-case を除く)。アーカイブの判定の分母
inline std::int64_t judged_feedback_count(const CardFeedbackSummary& summary) {
	return summary.great + summary.good + summary.poor;
}

}
