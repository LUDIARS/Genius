// Domain: embedding
#pragma once
//埋め込みの記憶の SQLite 版 (src/embedding/cache.ts の EmbeddingCache の移植)。約束は EmbeddingCacheStore
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include <lapilli/sqlite.hpp>

#include "clock/now_ms.hpp"
#include "embedding/embedding_cache_store.hpp"
#include "embedding/types.hpp"

namespace gn::embedding {

struct EmbeddingCacheOptions {
	clock::Clock clock;
};

class EmbeddingCache : public EmbeddingCacheStore {
public:
	explicit EmbeddingCache(lapilli::sqlite::Database& database, EmbeddingCacheOptions options = {});

	std::optional<Vector> get(const std::string& model, int dimension, const std::string& text) override;
	void set_many(const std::string& model, int dimension, std::span<const EmbeddingCacheWrite> entries) override;

private:
	lapilli::sqlite::Database& database_;
	clock::Clock clock_;
};

}
