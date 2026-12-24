// Domain: query-retrieval
#pragma once
//検索のベクトルの近傍の PostgreSQL 版 (src/services/query-vector-port.ts の移植、W4b-4)
//  近い順に limit 件を全件の正確な L2 距離で取り、active なカードと絞り込みで落とす (足りなくなっても取り直さない。vec0 と同じ手順)。
//  呼び出しごとに pool から接続を借りる
#include <portus/db.hpp>

#include "query/query_ports.hpp"

namespace gn::services {

class PgQueryVectorPort final : public query::QueryVectorPort {
public:
	PgQueryVectorPort(portus::DbPool& pool, int dimension);

	//次元の違うベクトルは embedding::EmbeddingError、limit・categories の不正は std::invalid_argument、
	//domain・visibility が語彙の外なら domain::ValidationError
	std::vector<query::VectorCandidate> search(const embedding::Vector& vector, const query::VectorSearchOptions& options) override;

private:
	portus::DbPool& pool_;
	int dimension_;
};

}
