// Domain: query-retrieval
#pragma once
//QueryService が使う口 (src/query/query-service.ts のインタフェースの部分)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "embedding/types.hpp"
#include "query/query_types.hpp"

namespace gn::query {

struct VectorCandidate {
	domain::CloneCard card;
	double distance = 0;
};

struct VectorSearchOptions {
	std::optional<std::string> domain;
	std::optional<std::string> visibility;
	std::optional<std::vector<std::string>> categories;	//このどれかのカテゴリのカードだけ (OR)
	std::int64_t limit = 0;
};

class QueryVectorPort {
public:
	virtual ~QueryVectorPort() = default;
	virtual std::vector<VectorCandidate> search(const embedding::Vector& vector, const VectorSearchOptions& options) = 0;
};

struct QueryLogEntry {
	QueryInput input;
	std::optional<double> top_similarity;	//top1 の 1 / (1 + 距離)。候補が 0 件なら null
	std::int64_t result_count = 0;
};

class QueryLogPort {
public:
	virtual ~QueryLogPort() = default;
	virtual void record(const QueryLogEntry& entry) = 0;
};

}
