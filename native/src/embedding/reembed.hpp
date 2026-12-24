// Domain: embedding
#pragma once
//埋め込みモデルの入れ替えの SQLite 版 (src/embedding/reembed.ts の移植)。手順は reembed_core
//  途中で失敗したら古い索引と古いモデルがそのまま残る
#include <cstdint>
#include <optional>
#include <string>

#include <lapilli/sqlite.hpp>

#include "cards/card_repository.hpp"
#include "embedding/cached_embedding_client.hpp"
#include "embedding/embedding_cache.hpp"
#include "embedding/model_registry.hpp"
#include "embedding/reembed_core.hpp"
#include "embedding/types.hpp"
#include "embedding/vector_store.hpp"

namespace gn::embedding {

class ReembedService {
public:
	//client と索引の次元が違う・batch_size が不正なら EmbeddingError
	ReembedService(lapilli::sqlite::Database& database, cards::CardRepository& cards, EmbeddingCache& cache, EmbeddingClient& client,
		EmbeddingModelRegistry& models, VectorStore& vectors, ReembedOptions options = {});

	ReembedResult run();

private:
	lapilli::sqlite::Database& database_;
	cards::CardRepository& cards_;
	EmbeddingCache& cache_;
	CachedEmbeddingClient client_;
	EmbeddingModelRegistry& models_;
	VectorStore& vectors_;
	std::int64_t batch_size_ = 64;
};

}
