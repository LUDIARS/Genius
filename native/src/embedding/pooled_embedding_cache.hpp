// Domain: embedding
#pragma once
//埋め込みの記憶の、呼び出しごとに pool から接続を借りる版。HTTP のスレッドと ingest の run から同時に呼ばれる所で使う
#include <optional>
#include <span>
#include <string>

#include <portus/db.hpp>

#include "embedding/embedding_cache.hpp"
#include "embedding/embedding_cache_store.hpp"

namespace gn::embedding {

class PooledEmbeddingCache final : public EmbeddingCacheStore {
public:
	//pool は cache より長く生きること
	explicit PooledEmbeddingCache(portus::DbPool& pool, EmbeddingCacheOptions options = {});

	std::optional<Vector> get(const std::string& model, int dimension, const std::string& text) override;
	void set_many(const std::string& model, int dimension, std::span<const EmbeddingCacheWrite> entries) override;

private:
	portus::DbPool& pool_;
	EmbeddingCacheOptions options_;
};

}
