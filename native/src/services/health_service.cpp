// Domain: http-api
#include "services/health_service.hpp"

#include <exception>
#include <utility>

namespace gn::services {

HealthService::HealthService(CardService& cards, embedding::EmbeddingClient& embedder, bool build_stale, log::WarningSink warning_sink)
	: cards_(cards), embedder_(embedder), build_stale_(build_stale),
	  warning_sink_(warning_sink ? std::move(warning_sink) : log::stderr_warning_sink()) {}

ReadinessStatus HealthService::ready() {
	bool ollama = true;
	try {
		embedder_.assert_ready();
	} catch (const std::exception& error) {
		ollama = false;
		warning_sink_(std::string("[health] Ollama unavailable: ") + error.what());
	}
	return {
		.ok = ollama,
		.model = embedder_.model(),
		.cards = cards_.count(),
		.ollama = ollama,
		.build_stale = build_stale_,
	};
}

}
