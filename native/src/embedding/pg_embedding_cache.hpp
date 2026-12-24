// Domain: embedding
#pragma once
//埋め込みの記憶の PostgreSQL 版 (embedding_cache の BYTEA)。約束は EmbeddingCacheStore、バイト列は SQLite 版と同じ (PG-c)
#include <optional>
#include <span>
#include <string>

#include "clock/now_ms.hpp"
#include "embedding/embedding_cache.hpp"
#include "embedding/embedding_cache_store.hpp"
#include "pg/session.hpp"

namespace gn::embedding {

class PgEmbeddingCache : public EmbeddingCacheStore {
public:
	explicit PgEmbeddingCache(pg::Session& session, EmbeddingCacheOptions options = {});

	std::optional<Vector> get(const std::string& model, int dimension, const std::string& text) override;
	void set_many(const std::string& model, int dimension, std::span<const EmbeddingCacheWrite> entries) override;

private:
	pg::Session& session_;
	clock::Clock clock_;
};

}
