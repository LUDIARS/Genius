// Domain: embedding
#include "embedding/cached_embedding_client.hpp"

#include <unordered_map>
#include <unordered_set>

#include "embedding/vector_codec.hpp"

namespace gn::embedding {

std::vector<Vector> CachedEmbeddingClient::embed(std::span<const std::string> texts) {
	if (texts.empty()) return {};

	std::unordered_map<std::string, Vector> vectors_by_text;
	std::vector<std::string> misses;
	std::unordered_set<std::string> missing;
	for (const auto& text : texts) {
		if (vectors_by_text.contains(text) || missing.contains(text)) continue;
		auto cached = cache_.get(model(), dimension(), text);
		if (cached) {
			vectors_by_text.emplace(text, std::move(*cached));
		} else {
			misses.push_back(text);
			missing.insert(text);
		}
	}

	if (!misses.empty()) {
		const std::vector<Vector> fresh = inner_.embed(misses);
		if (fresh.size() != misses.size()) {
			throw EmbeddingError("Embedding client returned " + std::to_string(fresh.size()) + " vectors for " + std::to_string(misses.size()) +
				" cache misses");
		}
		std::vector<EmbeddingCacheWrite> writes;
		writes.reserve(misses.size());
		for (std::size_t i = 0; i < misses.size(); ++i) {
			validate_vector(fresh[i], dimension(), "embedding " + std::to_string(i));
			writes.push_back({ misses[i], fresh[i] });
			vectors_by_text.emplace(misses[i], fresh[i]);
		}
		cache_.set_many(model(), dimension(), writes);
	}

	std::vector<Vector> out;
	out.reserve(texts.size());
	for (const auto& text : texts) {
		const auto found = vectors_by_text.find(text);
		if (found == vectors_by_text.end()) throw EmbeddingError("Embedding cache failed to preserve input order");
		out.push_back(found->second);
	}
	return out;
}

}
