// Domain: embedding
#include "embedding/embedding_cache_store.hpp"

#include <portus/crypto.hpp>

namespace gn::embedding {

std::string embedding_text_hash(const std::string& text) { return portus::hex(portus::sha256(text)); }

Vector EmbeddingCacheStore::require(const std::string& model, int dimension, const std::string& text) {
	auto vector = get(model, dimension, text);
	if (!vector) throw EmbeddingError("Embedding cache miss for precomputed text using model " + model);
	return std::move(*vector);
}

void EmbeddingCacheStore::set(const std::string& model, int dimension, const std::string& text, const Vector& vector) {
	const EmbeddingCacheWrite entry{ text, vector };
	set_many(model, dimension, std::span<const EmbeddingCacheWrite>(&entry, 1));
}

}
