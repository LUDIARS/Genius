// Domain: judgment-outcome
#include "outcome/lifelog/create_outcome_proposer.hpp"

#include <utility>

#include "distill/ollama_llm.hpp"
#include "embedding/ollama_client.hpp"
#include "outcome/lifelog/memoria_lifelog_reader.hpp"

namespace gn::outcome {

std::unique_ptr<OutcomeProposer> create_outcome_proposer(const config::GeniusConfig& config, portus::DbPool& pool, OutcomeProposerWiring wiring) {
	const log::WarningSink warn = wiring.warning_sink ? std::move(wiring.warning_sink) : log::stderr_warning_sink();
	const config::OutcomeLifelogConfig& lifelog = config.outcome.lifelog;
	if (!lifelog.enabled) {
		warn("[outcome] outcome proposals from the activity log are disabled (outcome.lifelog.enabled is false)");
		return nullptr;
	}
	if (!config.sources.memoria_base_url) {
		warn("[outcome] outcome proposals from the activity log are disabled (sources.memoriaBaseUrl is null)");
		return nullptr;
	}
	const net::Fetch fetch = net::or_default(std::move(wiring.fetch));
	auto reader = std::make_shared<const MemoriaLifelogReader>(MemoriaLifelogClientOptions{ .base_url = *config.sources.memoria_base_url, .fetch = fetch });
	return std::make_unique<OutcomeProposer>(pool,
		OutcomeProposerOptions{
			.collect = [reader](const LifelogPeriod& period, std::int64_t now) { return reader->collect(period, now); },
			//CachedEmbeddingClient は使わない: 記憶 (embedding_cache) に行動ログの痕跡が残る
			.embedder = std::make_unique<embedding::OllamaEmbeddingClient>(embedding::OllamaEmbeddingClientOptions{
				.base_url = config.embedding.base_url,
				.model = config.embedding.model,
				.dimension = config.embedding.dim,
				.fetch = fetch,
				.timeout_ms = std::nullopt,
				.num_gpu = config.embedding.num_gpu,
				.keep_alive = config.embedding.keep_alive,
			}),
			.llm = std::make_unique<distill::OllamaDistillLlm>(distill::OllamaDistillLlmOptions{
				.base_url = config.embedding.base_url,
				.model = lifelog.model,
				.fetch = fetch,
				.timeout_ms = std::nullopt,
				.readiness_timeout_ms = std::nullopt,
			}),
			.model = lifelog.model,
			.delay_days = config.outcome.followup_delay_days,
			.window_days = config.outcome.followup_window_days,
			.max_per_run = config.outcome.max_per_run,
			.filter = { .max_evidence = lifelog.max_evidence, .min_similarity = lifelog.min_similarity },
			.clock = std::move(wiring.clock),
			.warning_sink = warn,
		});
}

}
