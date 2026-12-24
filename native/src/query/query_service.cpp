// Domain: query-retrieval
#include "query/query_service.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "log/exception_type_name.hpp"
#include "text/js_string.hpp"

namespace gn::query {
namespace {

double steady_ms() {
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void validate_query_input(const QueryInput& input) {
	if (text::js_trim(input.text).empty()) throw std::invalid_argument("Query text must not be empty");
	if (input.k <= 0 || input.k > 100) throw std::invalid_argument("Query k must be an integer from 1 through 100");
	if (!input.categories) return;
	if (input.categories->empty()) throw std::invalid_argument("Query categories must not be an empty array");
	for (const auto& category : *input.categories) {
		if (text::js_trim(category).empty()) throw std::invalid_argument("Query categories must not contain empty values");
	}
}

//意味の近さが主で、Tier 1 と確信度は近い同士の順を決めるだけ
domain::ScoredCloneCard score_candidate(const VectorCandidate& candidate) {
	if (!std::isfinite(candidate.distance) || candidate.distance < 0) {
		throw std::runtime_error("Vector search returned invalid distance for card " + candidate.card.id);
	}
	const double semantic_score = 1 / (1 + candidate.distance);
	const double tier_score = candidate.card.source_tier == 1 ? 1 : 0;
	domain::ScoredCloneCard scored;
	static_cast<domain::CloneCard&>(scored) = candidate.card;
	scored.score = semantic_score * 0.85 + tier_score * 0.08 + candidate.card.confidence * 0.07;
	return scored;
}

}

QueryService::QueryService(QueryServiceOptions options) : options_(std::move(options)) {
	if (!options_.clock) options_.clock = steady_ms;
	if (!options_.warning_sink) options_.warning_sink = log::stderr_warning_sink();
}

QueryResult QueryService::query(const QueryInput& input) {
	auto results = query_many(std::span<const QueryInput>(&input, 1));
	if (results.empty()) throw std::runtime_error("Query batching returned an unexpected result count");
	return std::move(results.front());
}

std::vector<QueryResult> QueryService::query_many(std::span<const QueryInput> inputs) {
	if (inputs.empty()) return {};
	std::vector<std::string> texts;
	texts.reserve(inputs.size());
	for (const auto& input : inputs) {
		validate_query_input(input);
		texts.push_back(input.text);
	}

	const double started = options_.clock();
	const auto embedded = options_.embedder.embed(texts);
	if (embedded.size() != inputs.size()) throw std::runtime_error("Query embedder returned an unexpected vector count");

	std::vector<QueryResult> results;
	results.reserve(inputs.size());
	for (std::size_t i = 0; i < inputs.size(); ++i) {
		const QueryInput& input = inputs[i];
		const auto candidates = options_.vectors.search(embedded[i],
			{ .domain = input.domain, .visibility = input.visibility, .categories = input.categories, .limit = input.k * 4 });
		QueryResult result;
		result.cards.reserve(candidates.size());
		for (const auto& candidate : candidates) result.cards.push_back(score_candidate(candidate));
		std::ranges::stable_sort(result.cards, [](const auto& left, const auto& right) {
			return left.score != right.score ? left.score > right.score : left.id < right.id;
		});
		if (result.cards.size() > static_cast<std::size_t>(input.k)) result.cards.resize(static_cast<std::size_t>(input.k));
		//took_ms は検索そのものの時間。計測の書き込みを含めると API の返す latency が INSERT の分だけ水増しされるので、先に決めてから記録する
		result.took_ms = std::max(0.0, options_.clock() - started);
		record_query(input, candidates, result.cards.size());
		results.push_back(std::move(result));
	}
	return results;
}

void QueryService::record_query(const QueryInput& input, const std::vector<VectorCandidate>& candidates, std::size_t result_count) {
	if (options_.query_log == nullptr) return;
	std::string reason;
	try {
		//top1 の「類似度」は tier と確信度を混ぜたスコアではなく 1 / (1 + 距離)。検索ミスの閾値の判定を汚さない
		std::optional<double> best;
		for (const auto& candidate : candidates) best = best ? std::min(*best, candidate.distance) : candidate.distance;
		options_.query_log->record({
			.input = input,
			.top_similarity = best ? std::optional<double>(1 / (1 + *best)) : std::nullopt,
			.result_count = static_cast<std::int64_t>(result_count),
		});
		return;
	} catch (const std::exception& error) {
		//gn::pg の例外の文は SQLSTATE と制約名だけで、検索文そのものは含まない
		reason = log::exception_type_name(std::current_exception()) + ": " + error.what();
	} catch (...) {
		reason = "unknown";
	}
	//記録の失敗は検索の結果を覆さないが、黙って捨てない
	options_.warning_sink("Query log record failed (" + reason + "); the query itself succeeded");
}

}
