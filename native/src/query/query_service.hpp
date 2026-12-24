// Domain: query-retrieval
#pragma once
//検索 (src/query/query-service.ts の移植、W4b-4)
//  埋め込みはローカルの Ollama だけ。API・MCP・hook の全経路がここへ集まるので、検索ミスの計測 (query_log) の記録点もここ 1 か所
#include <functional>
#include <span>
#include <vector>

#include "embedding/types.hpp"
#include "log/warning_sink.hpp"
#include "query/query_ports.hpp"
#include "query/query_types.hpp"

namespace gn::query {

struct QueryServiceOptions {
	embedding::EmbeddingClient& embedder;
	QueryVectorPort& vectors;
	QueryLogPort* query_log = nullptr;	//nullptr = 計測しない (spec/feature/active-questioning.md §1.2)
	std::function<double()> clock{};	//単調な ms。空なら steady_clock
	log::WarningSink warning_sink{};	//空なら stderr
};

class QueryService {
public:
	explicit QueryService(QueryServiceOptions options);

	QueryResult query(const QueryInput& input);
	//全部の検索文を 1 回の埋め込みの呼び出しで符号化し、ベクトルの検索はそれぞれで行う (1 件ずつより 1 件あたり約 4 倍速い、
	//spec/feature/clone-db.md §6)。既に何件かの検索を持っている呼び出し側 (recall の評価など) のためのもの。
	//入力が不正なら std::invalid_argument
	std::vector<QueryResult> query_many(std::span<const QueryInput> inputs);

private:
	void record_query(const QueryInput& input, const std::vector<VectorCandidate>& candidates, std::size_t result_count);

	QueryServiceOptions options_;
};

}
