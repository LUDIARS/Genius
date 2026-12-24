// Domain: embedding
//@spec トラブルシューティング) / Re-embedding
#include "embedding/reembed.hpp"

#include "db/savepoint.hpp"

namespace gn::embedding {

ReembedService::ReembedService(lapilli::sqlite::Database& database, cards::CardRepository& cards, EmbeddingCache& cache,
	EmbeddingClient& client, EmbeddingModelRegistry& models, VectorStore& vectors, ReembedOptions options)
	: database_(database), cards_(cards), cache_(cache), client_(client, cache), models_(models), vectors_(vectors),
	  batch_size_(check_reembed_setup(client.dimension(), vectors.dimension(), options)) {}

ReembedResult ReembedService::run() {
	client_.assert_ready();
	const std::int64_t cards_reembedded = precompute_all_embeddings(cards_, client_, batch_size_);
	{
		db::Savepoint transaction(database_);
		replace_index_from_cache(cards_, cache_, client_, vectors_, batch_size_);
		models_.activate(client_.model(), client_.dimension());
		transaction.commit();
	}
	return {client_.model(), client_.dimension(), cards_reembedded};
}

}
