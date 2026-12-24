// Domain: ingest-pipeline
#include "ingest/ingest_options.hpp"

#include <algorithm>

#include "domain/safe_integer.hpp"
#include "readers/source_reader.hpp"

namespace gn::ingest {

bool is_tier_one_source(std::string_view source) {
	return std::ranges::find(TIER_ONE_SOURCES, source) != TIER_ONE_SOURCES.end();
}

bool is_tier_two_source(std::string_view source) {
	return std::ranges::find(TIER_TWO_SOURCES, source) != TIER_TWO_SOURCES.end();
}

NormalizedIngestOptions normalize_ingest_options(const IngestOptions& options) {
	const bool tier2 = options.tier2.value_or(false);
	const bool retry_failed = options.retry_failed.value_or(false);
	if (retry_failed && options.budget_files) throw IngestValidationError("retryFailed does not accept budgetFiles");
	const auto budget_files = options.budget_files;
	if (budget_files && !domain::is_positive_safe_integer(*budget_files)) {
		throw IngestValidationError("budgetFiles must be a positive integer");
	}
	//budgetFiles は Tier 2 の読み込みにしか効かないので、tier2 なしで受けると呼び出し側の上限を黙って落とすことになる
	if (budget_files && !tier2) throw IngestValidationError("budgetFiles requires tier2=true");
	std::vector<std::string> sources;
	if (options.sources) {
		for (const auto& source : *options.sources) {
			if (std::ranges::find(sources, source) == sources.end()) sources.push_back(source);
		}
	} else {
		for (const auto source : TIER_ONE_SOURCES) sources.emplace_back(source);
		if (tier2) {
			for (const auto source : TIER_TWO_SOURCES) sources.emplace_back(source);
		}
	}
	if (sources.empty()) throw IngestValidationError("At least one ingest source is required");
	for (const auto& source : sources) {
		//TS 版は型 (SourceName) と HTTP の検査が受ける前に断る。C++ 版はここで断る (distill_runs に読めない名前を残さない)
		if (!readers::is_source_name(source)) throw IngestValidationError("Unknown ingest source: " + source);
		if (is_tier_two_source(source) && !tier2) throw IngestValidationError("Tier 2 source requires tier2=true: " + source);
	}
	return {
		.sources = std::move(sources),
		.tier2 = tier2,
		.budget_files = budget_files,
		.allow_missing = options.allow_missing.value_or(false),
		.retry_failed = retry_failed,
	};
}

}
