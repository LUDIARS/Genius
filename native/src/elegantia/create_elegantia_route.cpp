// Domain: elegantia-route
#include "elegantia/create_elegantia_route.hpp"

#include <utility>

namespace gn::elegantia {

std::unique_ptr<ElegantiaQualityRouter> create_elegantia_route(const config::GeniusConfig& config, ElegantiaRouteWiring wiring) {
	const log::WarningSink warn = wiring.warning_sink ? std::move(wiring.warning_sink) : log::stderr_warning_sink();
	if (!config.elegantia.base_url.has_value()) {
		warn("[elegantia] antipattern registration is disabled (elegantia.enabled is false)");
		return nullptr;
	}
	auto sink = std::make_shared<ElegantiaClient>(ElegantiaClientOptions{
		.base_url = *config.elegantia.base_url,
		.timeout_ms = config.elegantia.timeout_ms,
		.fetch = std::move(wiring.fetch),
	});
	return std::make_unique<ElegantiaQualityRouter>(ElegantiaQualityRouterOptions{
		.card_by_id = std::move(wiring.card_by_id),
		.outbox = wiring.outbox,
		.classifier = wiring.classifier,
		.sink = std::move(sink),
		.threshold = config.elegantia.threshold,
		.max_per_run = config.elegantia.max_per_run,
		.warning_sink = warn,
	});
}

}
