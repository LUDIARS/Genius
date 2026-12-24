// Domain: notification
#include "ingest/create_run_notifier.hpp"

#include <utility>

namespace gn::ingest {

std::unique_ptr<ConcordiaRunNotifier> create_run_notifier(const config::GeniusConfig& config, net::Fetch fetch, const log::WarningSink& warning_sink) {
	if (!config.notify.concordia_base_url.has_value()) {
		(warning_sink ? warning_sink : log::stderr_warning_sink())("[notify] Concordia run notification is disabled (notify.concordiaBaseUrl is null)");
		return nullptr;
	}
	return std::make_unique<ConcordiaRunNotifier>(ConcordiaRunNotifierOptions{ .base_url = *config.notify.concordia_base_url, .fetch = std::move(fetch) });
}

}
