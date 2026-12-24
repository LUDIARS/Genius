// Domain: cli-and-eval
#pragma once
//検索の再現率 recall@k (src/eval/recall.ts の移植)
//  正解の出典 (source_ref) のうち、検索が返したカードに入っていたものの割合。全部の検索文を 1 回の呼び出しで渡す
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "query/query_types.hpp"

namespace gn::eval {

struct GoldRecord {
	std::string query;
	std::vector<std::string> expected_source_refs;
};

struct RecallEvaluation {
	std::int64_t k = 0;
	std::int64_t queries = 0;
	std::int64_t expected = 0;
	std::int64_t hits = 0;
	double recall = 0;

	bool operator==(const RecallEvaluation&) const = default;
};

//検索ごとに、返ったカードの source_ref の一覧を返す口 (実体は QueryService か Genius の HTTP クライアント)
using RecallQuery = std::function<std::vector<std::vector<std::string>>(std::span<const query::QueryInput> inputs)>;

//k が正でない・正解が 1 件も無いなら std::invalid_argument、返った数が合わなければ std::runtime_error
RecallEvaluation evaluate_recall_at_k(std::span<const GoldRecord> records, const RecallQuery& query, std::int64_t k = 8);

}
