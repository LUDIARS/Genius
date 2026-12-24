// Domain: embedding
//@spec clone_vec — ベクトル索引
#pragma once
//clone_vec (pgvector の vector(1024)) の読み書きと KNN 検索。embedding/vector_store の SQLite 版 (vec0) と同じ約束 (PG-c)
//  検索は k の 4 倍の候補を全件の正確な L2 距離で取り、active なカードと絞り込みで落としてから k 件に詰める (vec0 と同じ手順)。
//  距離が同じ候補は card_id のバイト順で並べる (vec0 は内部の rowid 順。距離が厳密に等しいときだけの差)
#include <cstdint>
#include <string>
#include <vector>

#include "embedding/types.hpp"
#include "embedding/vector_store.hpp"
#include "pg/session.hpp"

namespace gn::embedding {

class PgVectorStore {
public:
	//clone_vec の列は 1024 次元固定。ほかの次元は EmbeddingError
	explicit PgVectorStore(pg::Session& session, int dimension = 1024);

	int dimension() const { return dimension_; }
	void insert(const std::string& card_id, const Vector& vector);
	void upsert(const std::string& card_id, const Vector& vector);	//消してから入れる (1 つのトランザクション)
	bool remove(const std::string& card_id);
	void clear();
	std::int64_t count();
	std::vector<VectorMatch> search(const Vector& query, std::int64_t k, const VectorSearchFilters& filters = {});

private:
	pg::Session& session_;
	int dimension_;
};

}
