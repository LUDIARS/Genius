// Domain: embedding
#pragma once
//埋め込みの記憶 (EmbeddingCacheStore: SQLite 版か PostgreSQL 版) を前に置いた EmbeddingClient (src/embedding/cache.ts の CachedEmbeddingClient の移植)
//  同じ本文は 1 回だけ問い合わせ、外れた分だけをまとめて内側のクライアントへ渡し、入力の順で返す
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "embedding/embedding_cache_store.hpp"
#include "embedding/types.hpp"

namespace gn::embedding {

class CachedEmbeddingClient : public EmbeddingClient {
public:
	CachedEmbeddingClient(EmbeddingClient& inner, EmbeddingCacheStore& cache) : inner_(inner), cache_(cache) {}

	const std::string& model() const override { return inner_.model(); }
	int dimension() const override { return inner_.dimension(); }
	void assert_ready() override { inner_.assert_ready(); }
	std::vector<Vector> embed(std::span<const std::string> texts) override;

private:
	EmbeddingClient& inner_;
	EmbeddingCacheStore& cache_;
};

}
