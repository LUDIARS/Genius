// Domain: embedding
//@spec clone_vec — ベクトル索引
#pragma once
//clone_vec (sqlite-vec の vec0) の読み書きと KNN 検索 (src/embedding/vector-store.ts の移植)
//  検索は k の 4 倍の候補を vec0 から取り、active なカードと絞り込みで落としてから k 件に詰める
#include <optional>
#include <string>
#include <vector>

#include <lapilli/sqlite.hpp>

#include "domain/card.hpp"
#include "embedding/types.hpp"

namespace gn::embedding {

struct VectorSearchFilters {
	std::optional<std::string> domain;
	std::optional<std::string> visibility;
};

struct VectorMatch {
	domain::CloneCard card;
	double distance = 0;
};

class VectorStore {
public:
	//clone_vec の列は 1024 次元固定。ほかの次元は EmbeddingError
	explicit VectorStore(lapilli::sqlite::Database& database, int dimension = 1024);

	int dimension() const { return dimension_; }
	void insert(const std::string& card_id, const Vector& vector);
	void upsert(const std::string& card_id, const Vector& vector);	//消してから入れる (重複させない)
	bool remove(const std::string& card_id);
	void clear();
	std::int64_t count();
	std::vector<VectorMatch> search(const Vector& query, std::int64_t k, const VectorSearchFilters& filters = {});

private:
	lapilli::sqlite::Database& database_;
	int dimension_;
};

}
