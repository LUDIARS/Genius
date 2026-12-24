// Domain: embedding
//@spec トラブルシューティング) / Re-embedding
#include "embedding/reembed_core.hpp"

namespace gn::embedding {

std::int64_t check_reembed_setup(int client_dimension, int index_dimension, const ReembedOptions& options) {
	constexpr std::int64_t max_safe = 9007199254740991LL;
	if (client_dimension != index_dimension) {
		throw EmbeddingError("Cannot reembed " + std::to_string(index_dimension) + "-dimensional index with " + std::to_string(client_dimension) +
			"-dimensional model");
	}
	const std::int64_t batch_size = options.batch_size.value_or(64);
	if (batch_size <= 0 || batch_size > max_safe) throw EmbeddingError("reembed batchSize must be a positive integer");
	return batch_size;
}

}
