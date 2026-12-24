// Domain: embedding
//@spec トラブルシューティング) / Re-embedding
#pragma once
//埋め込みモデルの入れ替えの手順 (src/embedding/reembed.ts の移植)。SQLite 版 ReembedService と PostgreSQL 版 PgReembedService が使う
//  1. 全カードの埋め込みを記憶へ作り切る (ここで失敗しても索引とモデルは古いまま)
//  2. 呼び出し側の 1 つのトランザクションの中で、索引を記憶から作り直し、active なモデルを入れ替える
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "domain/card_schema.hpp"
#include "embedding/cached_embedding_client.hpp"
#include "embedding/embedding_cache_store.hpp"
#include "embedding/types.hpp"

namespace gn::embedding {

struct ReembedOptions {
	std::optional<std::int64_t> batch_size;	//無ければ 64
};

struct ReembedResult {
	std::string model;
	int dimension = 0;
	std::int64_t cards_reembedded = 0;

	bool operator==(const ReembedResult&) const = default;
};

//client と索引の次元が違う・batch_size が不正なら EmbeddingError。使う batch_size を返す
std::int64_t check_reembed_setup(int client_dimension, int index_dimension, const ReembedOptions& options);

//Cards は list_page_after_id(after_id, limit) を持つ repository (SQLite 版か PostgreSQL 版)
template <class Cards>
std::int64_t precompute_all_embeddings(Cards& cards, CachedEmbeddingClient& client, std::int64_t batch_size) {
	std::optional<std::string> after_id;
	std::int64_t total = 0;
	while (true) {
		const auto page = cards.list_page_after_id(after_id, batch_size);
		if (page.empty()) return total;
		std::vector<std::string> texts;
		texts.reserve(page.size());
		for (const auto& card : page) texts.push_back(domain::card_embedding_text(card));
		client.embed(texts);
		total += static_cast<std::int64_t>(page.size());
		after_id = page.back().id;
	}
}

//Vectors は clear() と insert(card_id, vector) を持つベクトルの保存先
template <class Cards, class Vectors>
void replace_index_from_cache(Cards& cards, EmbeddingCacheStore& cache, const CachedEmbeddingClient& client, Vectors& vectors,
	std::int64_t batch_size) {
	vectors.clear();
	std::optional<std::string> after_id;
	while (true) {
		const auto page = cards.list_page_after_id(after_id, batch_size);
		if (page.empty()) return;
		for (const auto& card : page) {
			vectors.insert(card.id, cache.require(client.model(), client.dimension(), domain::card_embedding_text(card)));
		}
		after_id = page.back().id;
	}
}

}
