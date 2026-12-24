// Domain: embedding
#pragma once
//埋め込みモデルの入れ替えの PostgreSQL 版 (手順は reembed_core、SQLite 版 ReembedService と同じ約束、PG-c)
//  索引の作り直しとモデルの入れ替えは Session の 1 つのトランザクション。途中で失敗したら古い索引と古いモデルが残る
#include <cstdint>

#include "cards/pg_card_repository.hpp"
#include "embedding/cached_embedding_client.hpp"
#include "embedding/pg_embedding_cache.hpp"
#include "embedding/pg_model_registry.hpp"
#include "embedding/pg_vector_store.hpp"
#include "embedding/reembed_core.hpp"
#include "pg/session.hpp"

namespace gn::embedding {

class PgReembedService {
public:
	//client と索引の次元が違う・batch_size が不正なら EmbeddingError
	PgReembedService(pg::Session& session, cards::PgCardRepository& cards, PgEmbeddingCache& cache, EmbeddingClient& client,
		PgEmbeddingModelRegistry& models, PgVectorStore& vectors, ReembedOptions options = {});

	ReembedResult run();

private:
	pg::Session& session_;
	cards::PgCardRepository& cards_;
	PgEmbeddingCache& cache_;
	CachedEmbeddingClient client_;
	PgEmbeddingModelRegistry& models_;
	PgVectorStore& vectors_;
	std::int64_t batch_size_;
};

}
