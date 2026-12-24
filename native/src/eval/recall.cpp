// Domain: cli-and-eval
#include "eval/recall.hpp"

#include <set>
#include <stdexcept>

namespace gn::eval {

RecallEvaluation evaluate_recall_at_k(std::span<const GoldRecord> records, const RecallQuery& query, std::int64_t k) {
	if (k < 1) throw std::invalid_argument("Recall k must be a positive integer");
	if (records.empty()) throw std::invalid_argument("Recall evaluation requires at least one gold record");

	std::vector<query::QueryInput> inputs;
	inputs.reserve(records.size());
	for (const auto& record : records) {
		query::QueryInput input;
		input.text = record.query;
		input.k = k;
		inputs.push_back(std::move(input));
	}
	const auto results = query(inputs);
	if (results.size() != records.size()) {
		throw std::runtime_error("Batched query returned " + std::to_string(results.size()) + " results for " + std::to_string(records.size()) + " records");
	}

	RecallEvaluation evaluation{ .k = k, .queries = static_cast<std::int64_t>(records.size()), .expected = 0, .hits = 0, .recall = 0 };
	for (std::size_t i = 0; i < records.size(); ++i) {
		const std::set<std::string> retrieved(results[i].begin(), results[i].end());
		evaluation.expected += static_cast<std::int64_t>(records[i].expected_source_refs.size());
		for (const auto& source_ref : records[i].expected_source_refs) evaluation.hits += retrieved.contains(source_ref) ? 1 : 0;
	}
	evaluation.recall = static_cast<double>(evaluation.hits) / static_cast<double>(evaluation.expected);
	return evaluation;
}

}
