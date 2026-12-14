#pragma once
//埋め込みモデルの入れ替え (src/embedding/reembed.ts の移植)
//  先に全カードの埋め込みをキャッシュへ作り切ってから、1 つのトランザクションでベクトルの索引と active なモデルを入れ替える。
//  途中で失敗したら古い索引と古いモデルがそのまま残る
#include <cstdint>
#include <optional>
#include <string>

#include <lapilli/sqlite.hpp>

#include "cards/card_repository.hpp"
#include "embedding/cached_embedding_client.hpp"
#include "embedding/embedding_cache.hpp"
#include "embedding/model_registry.hpp"
#include "embedding/types.hpp"
#include "embedding/vector_store.hpp"

namespace gn::embedding {

struct ReembedOptions {
	std::optional<std::int64_t> batch_size;	//無ければ 64
};

struct ReembedResult {
	std::string model;
	int dimension = 0;
	std::int64_t cards_reembedded = 0;

	bool operator==(const ReembedResult&) const = default;
};

class ReembedService {
public:
	//client と索引の次元が違う・batch_size が不正なら EmbeddingError
	ReembedService(lapilli::sqlite::Database& database, cards::CardRepository& cards, EmbeddingCache& cache, EmbeddingClient& client,
		EmbeddingModelRegistry& models, VectorStore& vectors, ReembedOptions options = {});

	ReembedResult run();

private:
	std::int64_t precompute_all();
	void replace_index_from_cache();

	lapilli::sqlite::Database& database_;
	cards::CardRepository& cards_;
	EmbeddingCache& cache_;
	CachedEmbeddingClient client_;
	EmbeddingModelRegistry& models_;
	VectorStore& vectors_;
	std::int64_t batch_size_ = 64;
};

}
