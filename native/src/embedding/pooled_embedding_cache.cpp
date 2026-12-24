// Domain: embedding
#include "embedding/pooled_embedding_cache.hpp"

#include <utility>

#include "embedding/pg_embedding_cache.hpp"
#include "pg/session.hpp"

namespace gn::embedding {

PooledEmbeddingCache::PooledEmbeddingCache(portus::DbPool& pool, EmbeddingCacheOptions options) : pool_(pool), options_(std::move(options)) {}

std::optional<Vector> PooledEmbeddingCache::get(const std::string& model, int dimension, const std::string& text) {
	pg::Session session(pool_);
	return PgEmbeddingCache(session, options_).get(model, dimension, text);
}

void PooledEmbeddingCache::set_many(const std::string& model, int dimension, std::span<const EmbeddingCacheWrite> entries) {
	pg::Session session(pool_);
	PgEmbeddingCache(session, options_).set_many(model, dimension, entries);
}

}
