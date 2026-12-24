// Domain: judgment-outcome
#pragma once
//判断の outcome (src/domain/outcome.ts)。統制語彙と上限は migration 011 の CHECK もここを正本にする
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "domain/card.hpp"

namespace gn::domain {

inline constexpr std::array<std::string_view, 2> OUTCOME_VERDICTS = { "match", "mismatch" };
inline constexpr std::array<std::string_view, 4> OUTCOME_RECORDED_VIA = { "api", "ui", "cli", "discord" };
//採用した判断はカードの judgment をそのまま写すことがあるので、カード本文と同じ上限
inline constexpr std::size_t MAX_OUTCOME_TEXT_LENGTH = MAX_CARD_TEXT_LENGTH;

//1 枚のカードの outcome (判断者本人が記録する「その判断を採って実際どうなったか」)
struct CardOutcome {
	std::string card_id;
	std::string adopted_decision;	//実際に採用した判断 (カードの judgment と違うこともある)
	std::string actual_result;
	std::string verdict;			//OUTCOME_VERDICTS
	std::string recorded_by;
	std::string recorded_via;		//OUTCOME_RECORDED_VIA
	std::int64_t recorded_at = 0;	//サーバ時計の epoch ms

	bool operator==(const CardOutcome&) const = default;
};

//outcome の記録の入力 (recordOutcomeInputSchema)。記録の経路と時刻はサーバが付ける
struct RecordOutcomeInput {
	std::string adopted_decision;
	std::string actual_result;
	std::string verdict;	//OUTCOME_VERDICTS
	std::string recorded_by;
};

//card_outcomes の 1 行
struct CardOutcomeRow {
	std::string card_id;
	std::string adopted_decision;
	std::string actual_result;
	std::string verdict;
	std::string recorded_by;
	std::string recorded_via;
	std::int64_t recorded_at = 0;
};

//DB 行 → outcome。行が無い (既存カード・未記入) は std::nullopt。
//統制語彙の外の値は読み替えずに ValidationError を投げる (DB の CHECK を迂回した値を黙って通さない)
std::optional<CardOutcome> to_card_outcome(const std::optional<CardOutcomeRow>& row);

}
