// Domain: judgment-outcome
#pragma once
//カードに近い出来事だけを残す (spec/feature/outcome-lifelog.md §4)
//  カードの situation と judgment を並べた 1 つの文と、出来事のテキストのコサイン類似度で上から max_evidence 件。
//  いちばん近いものでも min_similarity に届かなければ空を返す (LLM を呼ばずに unknown にする)。
//  渡す embedder は記憶の付かないローカルのクライアントにする (embedding_cache に行動ログの痕跡を残さない)
#include <cstdint>
#include <string>
#include <vector>

#include "embedding/types.hpp"
#include "outcome/lifelog/lifelog_event.hpp"

namespace gn::outcome {

struct EvidenceFilterOptions {
	std::int64_t max_evidence = 0;
	double min_similarity = 0;
};

//どちらかが零ベクトルなら 0。次元が違えば embedding::EmbeddingError
double cosine_similarity(const embedding::Vector& a, const embedding::Vector& b);

//残した出来事を元の順 (日付の順) で返す
std::vector<LifelogEvent> filter_evidence(embedding::EmbeddingClient& embedder, const std::string& card_text, const std::vector<LifelogEvent>& events,
	const EvidenceFilterOptions& options);

}
