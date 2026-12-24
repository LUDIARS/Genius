// Domain: judgment-outcome
#pragma once
//行動ログから作る outcome の案 (spec/feature/outcome-lifelog.md §5.2・§6)。C++ 版だけの型で Node 版には無い
//  案は人が確定するまで outcome ではない。根拠は種類・日付・Memoria 側の id だけで、行動ログの本文は持たない
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gn::domain {

inline constexpr std::array<std::string_view, 3> OUTCOME_PROPOSAL_STATUSES = { "proposed", "confirmed", "rejected" };
inline constexpr std::array<std::string_view, 3> OUTCOME_PROPOSAL_ACTIONS = { "confirm", "correct", "reject" };
inline constexpr std::size_t MAX_OUTCOME_DECIDER_LENGTH = 64;	//card_outcomes.recorded_by と同じ

struct OutcomeEvidence {
	std::string kind;	//"git_commit"・"work_time" など
	std::string date;	//ローカルの日付 (YYYY-MM-DD)
	std::optional<std::string> memoria_id;	//Memoria 側の id。1 日や期間をまとめた数値には id が無い (null)

	bool operator==(const OutcomeEvidence&) const = default;
};

//種類ごとの件数と期間。根拠のうち、loopback の外 (Discord など) へ転送してよいのはこれだけ (§6.1)
struct OutcomeEvidenceSummary {
	std::string kind;
	std::int64_t count = 0;
	std::string first_date;
	std::string last_date;

	bool operator==(const OutcomeEvidenceSummary&) const = default;
};

struct OutcomeProposal {
	std::string card_id;
	std::string verdict;	//OUTCOME_VERDICTS (unknown は案にしない)
	std::string adopted_decision;
	std::string actual_result;
	std::vector<OutcomeEvidence> evidence;
	std::vector<std::string> skipped_kinds;	//Memoria に API が無い・期間中のデータが無いので読めなかった種類 (§3)
	double confidence = 0;
	std::string model;
	std::string status;	//OUTCOME_PROPOSAL_STATUSES
	//人が決めた verdict。confirm は案のまま、correct は人の書いたもの、reject と未確定は null
	std::optional<std::string> decided_verdict;
	std::optional<std::string> decided_by;
	std::optional<std::int64_t> decided_at;
	std::int64_t created_at = 0;

	bool operator==(const OutcomeProposal&) const = default;
};

//新しい案の中身 (状態と時刻は保存する側が付ける)
struct OutcomeProposalDraft {
	std::string card_id;
	std::string verdict;
	std::string adopted_decision;
	std::string actual_result;
	std::vector<OutcomeEvidence> evidence;
	std::vector<std::string> skipped_kinds;
	double confidence = 0;
	std::string model;
};

//確定の操作 (POST /api/clone/outcome-proposals/:cardId/decision の本文)。
//verdict・adopted_decision・actual_result は correct のときだけ、3 つとも要る
struct OutcomeProposalDecision {
	std::string action;	//OUTCOME_PROPOSAL_ACTIONS
	std::string by;
	std::string via;	//OUTCOME_RECORDED_VIA
	std::optional<std::string> verdict{};
	std::optional<std::string> adopted_decision{};
	std::optional<std::string> actual_result{};
};

//案の当たり具合 (§7)
struct OutcomeProposalStats {
	std::int64_t proposed = 0;	//人の確定を待つ案
	std::int64_t confirmed = 0;	//verdict が当たっていた案 (confirm と、文だけを直した correct)
	std::int64_t corrected = 0;	//人が verdict を変えた案
	std::int64_t rejected = 0;	//捨てた案
	std::int64_t unknown = 0;	//行動ログから決められなかったカード (案が無いものだけ)

	bool operator==(const OutcomeProposalStats&) const = default;
};

//根拠を種類ごとにまとめる。並びは最初の日付の早い順、同じなら種類の名前順
std::vector<OutcomeEvidenceSummary> summarize_outcome_evidence(const std::vector<OutcomeEvidence>& evidence);

}
