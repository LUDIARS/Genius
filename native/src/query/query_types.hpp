// Domain: query-retrieval
#pragma once
//検索の入力と結果 (src/api/contracts.ts の QueryInput・QueryResult)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "domain/card.hpp"

namespace gn::query {

struct QueryInput {
	std::string text;
	std::optional<std::string> domain;
	std::optional<std::string> visibility;
	//統制語彙のカテゴリのどれか (OR)。省略 = 全部
	std::optional<std::vector<std::string>> categories;
	std::int64_t k = 0;
};

struct QueryResult {
	std::vector<domain::ScoredCloneCard> cards;
	double took_ms = 0;
};

}
