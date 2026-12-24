// Domain: judgment-outcome
#pragma once
//行動ログから outcome の案を作る (spec/feature/outcome-lifelog.md §2 の [1]〜[3]、W4c)
//  集める (Memoria) → 絞る (ローカルの埋め込み) → 案を作る (ローカルの LLM) → 保存。1 枚の失敗はその回の記録に数えて次のカードへ進み、
//  outcome には何も書かない。DB の接続は読み書きのときだけ借り、Memoria と LLM を待つ間は返す
//@implements SPEC-GENIUS-OUTCOME-LIFELOG
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <portus/db.hpp>

#include "clock/now_ms.hpp"
#include "distill/distill_llm.hpp"
#include "domain/outcome_proposal.hpp"
#include "embedding/types.hpp"
#include "log/warning_sink.hpp"
#include "outcome/lifelog/evidence_filter.hpp"
#include "outcome/lifelog/lifelog_event.hpp"
#include "outcome/pg_outcome_proposal_repository.hpp"

namespace gn::outcome {

struct OutcomeProposerOptions {
	std::function<LifelogCollection(const LifelogPeriod& period, std::int64_t now)> collect;	//MemoriaLifelogReader::collect
	std::unique_ptr<embedding::EmbeddingClient> embedder;	//記憶の付かないローカルのクライアント
	std::unique_ptr<distill::DistillLlm> llm;				//ローカルの Ollama
	std::string model;	//案に残すモデルの名前
	std::int64_t delay_days = 0;
	std::int64_t window_days = 0;
	std::int64_t max_per_run = 0;
	EvidenceFilterOptions filter{};
	clock::Clock clock{};
	log::WarningSink warning_sink{};	//空なら stderr
};

struct OutcomeProposerCounts {
	std::int64_t proposed = 0;
	std::int64_t unknown = 0;
	std::int64_t failed = 0;

	bool operator==(const OutcomeProposerCounts&) const = default;
};

class OutcomeProposer {
public:
	//口のどれかが空なら std::invalid_argument
	OutcomeProposer(portus::DbPool& pool, OutcomeProposerOptions options);

	//ingest の後の 1 回 (「結果は?」の配信の直前、同じ窓)。limit を渡さなければ設定の max_per_run
	OutcomeProposerCounts run(std::optional<std::int64_t> limit = std::nullopt);
	//1 枚を指して作る (窓は見ない)。案ができなければ nullopt (unknown か失敗。失敗は警告に出す)。
	//無いカードは cards::CardNotFoundError、discard 済みは cards::CardDiscardedError、outcome か人の決めた案があれば OutcomeProposalConflictError
	std::optional<domain::OutcomeProposal> propose(const std::string& card_id);

private:
	std::string attempt(const domain::CloneCard& card);	//記録した結果 ("proposed" | "unknown" | "failed")
	std::optional<domain::OutcomeProposalDraft> draft(const domain::CloneCard& card, LifelogCollection& collection);

	portus::DbPool& pool_;
	OutcomeProposerOptions options_;
};

}
