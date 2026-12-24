// Domain: embedding
//@spec トラブルシューティング) / Re-embedding
#include "embedding/pg_reembed.hpp"

namespace gn::embedding {

PgReembedService::PgReembedService(pg::Session& session, cards::PgCardRepository& cards, PgEmbeddingCache& cache, EmbeddingClient& client,
	PgEmbeddingModelRegistry& models, PgVectorStore& vectors, ReembedOptions options)
	: session_(session), cards_(cards), cache_(cache), client_(client, cache), models_(models), vectors_(vectors),
	  batch_size_(check_reembed_setup(client.dimension(), vectors.dimension(), options)) {}

ReembedResult PgReembedService::run() {
	client_.assert_ready();
	const std::int64_t cards_reembedded = precompute_all_embeddings(cards_, client_, batch_size_);
	session_.transaction([&] {
		replace_index_from_cache(cards_, cache_, client_, vectors_, batch_size_);
		models_.activate(client_.model(), client_.dimension());
	});
	return { client_.model(), client_.dimension(), cards_reembedded };
}

}
