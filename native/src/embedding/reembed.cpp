#include "embedding/reembed.hpp"

#include "db/savepoint.hpp"

namespace gn::embedding {
namespace {

constexpr std::int64_t MAX_SAFE_INTEGER = 9007199254740991LL;

}

ReembedService::ReembedService(lapilli::sqlite::Database& database, cards::CardRepository& cards, EmbeddingCache& cache,
	EmbeddingClient& client, EmbeddingModelRegistry& models, VectorStore& vectors, ReembedOptions options)
	: database_(database), cards_(cards), cache_(cache), client_(client, cache), models_(models), vectors_(vectors) {
	if (client.dimension() != vectors.dimension()) {
		throw EmbeddingError("Cannot reembed " + std::to_string(vectors.dimension()) + "-dimensional index with " +
			std::to_string(client.dimension()) + "-dimensional model");
	}
	const std::int64_t batch_size = options.batch_size.value_or(64);
	if (batch_size <= 0 || batch_size > MAX_SAFE_INTEGER) throw EmbeddingError("reembed batchSize must be a positive integer");
	batch_size_ = batch_size;
}

std::int64_t ReembedService::precompute_all() {
	std::optional<std::string> after_id;
	std::int64_t total = 0;
	while (true) {
		const auto page = cards_.list_page_after_id(after_id, batch_size_);
		if (page.empty()) return total;
		std::vector<std::string> texts;
		texts.reserve(page.size());
		for (const auto& card : page) texts.push_back(domain::card_embedding_text(card));
		client_.embed(texts);
		total += static_cast<std::int64_t>(page.size());
		after_id = page.back().id;
	}
}

void ReembedService::replace_index_from_cache() {
	vectors_.clear();
	std::optional<std::string> after_id;
	while (true) {
		const auto page = cards_.list_page_after_id(after_id, batch_size_);
		if (page.empty()) return;
		for (const auto& card : page) {
			vectors_.insert(card.id, cache_.require(client_.model(), client_.dimension(), domain::card_embedding_text(card)));
		}
		after_id = page.back().id;
	}
}

ReembedResult ReembedService::run() {
	client_.assert_ready();
	const std::int64_t cards_reembedded = precompute_all();
	{
		db::Savepoint transaction(database_);
		replace_index_from_cache();
		models_.activate(client_.model(), client_.dimension());
		transaction.commit();
	}
	return {client_.model(), client_.dimension(), cards_reembedded};
}

}
