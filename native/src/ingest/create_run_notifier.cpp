// Domain: notification
#include "ingest/create_run_notifier.hpp"

#include <algorithm>
#include <utility>

#include "config/errors.hpp"
#include "text/js_string.hpp"

namespace gn::ingest {

std::string read_concordia_client_token(const config::EnvironmentLookup& environment) {
	const auto value = environment(CONCORDIA_CLIENT_TOKEN_VARIABLE);
	if (!value) return {};
	std::string token = text::js_trim(*value);
	const bool printable = std::ranges::all_of(token, [](char c) { return c > ' ' && c <= '~'; });
	if (token.empty() || !printable) throw config::ConfigError(std::string(CONCORDIA_CLIENT_TOKEN_VARIABLE) + " must be printable ASCII without spaces");
	return token;
}

std::unique_ptr<ConcordiaRunNotifier> create_run_notifier(const config::GeniusConfig& config, net::Fetch fetch, const log::WarningSink& warning_sink,
	const std::string& client_token) {
	if (!config.notify.concordia_base_url.has_value()) {
		(warning_sink ? warning_sink : log::stderr_warning_sink())("[notify] Concordia run notification is disabled (notify.concordiaBaseUrl is null)");
		return nullptr;
	}
	return std::make_unique<ConcordiaRunNotifier>(ConcordiaRunNotifierOptions{
		.base_url = *config.notify.concordia_base_url, .fetch = std::move(fetch), .client_token = client_token });
}

}
