// Domain: cli-and-eval
//@spec Genius API / 設定 / CLI
#include "commands/serve_command.hpp"

#include <exception>
#include <memory>
#include <optional>
#include <utility>

#include "ingest/create_run_notifier.hpp"
#include "ingest/ingest_service.hpp"
#include "json/stringify.hpp"
#include "runtime/http_transport.hpp"
#include "runtime/shutdown_resources.hpp"
#include "runtime/stop_signal.hpp"
#include "wire/link_config.hpp"
#include "wire/link_host.hpp"

namespace gn::commands {
namespace {

bool is_loopback_bind(const std::string& host) { return host == "127.0.0.1" || host == "localhost" || host == "::1"; }

//Genius は認証を持たない。loopback の外で待ち受けるのは設定に書かれたときだけで、そのときは黙らずに 1 行出す (spec/feature/operations.md §5)
std::string listen_line(const config::LoadedGeniusConfig& config, int port) {
	std::string line = "[listen] " + json::stringify(json::Value(config.server.bind_host)) + ":" + std::to_string(port);
	if (!is_loopback_bind(config.server.bind_host)) {
		line += " — reachable beyond this machine; access control is expected in front of Genius. Block direct listener access. allowedOrigins="
			+ std::to_string(config.server.allowed_origins.size());
	}
	return line;
}

std::unique_ptr<wire::LinkHost> open_service_link(const std::optional<wire::LinkConfig>& config, runtime::GeniusRuntime& genius, const std::string& name, std::ostream& err) {
	if (!config) return nullptr;
	ingest::IngestService& ingest = genius.ingest();
	auto link = std::make_unique<wire::LinkHost>(wire::LinkHostOptions{
		.config = *config,
		.pool = genius.pool(),
		.services = genius.services(),
		.ingest = { .check = [&ingest](const ingest::IngestOptions& options) { ingest.check(options); },
			.start = [&ingest](const ingest::IngestOptions& options, ingest::IngestFollow follow) { return ingest.start(options, std::move(follow)); } },
		.log = log::stderr_warning_sink(),
		.local_name = name,
	});
	err << "[service-link] open on this machine; own key sha256 " << link->key_sha256() << std::endl;
	return link;
}

}

int run_serve_command(ServeOptions options, std::ostream& err) {
	std::unique_ptr<runtime::GeniusRuntime> genius;
	std::unique_ptr<runtime::HttpTransport> server;
	std::unique_ptr<wire::LinkHost> link;
	std::optional<runtime::StopSignal> signal;
	int port = 0;
	try {
		const config::EnvironmentLookup environment = options.runtime.config.environment ? options.runtime.config.environment : config::process_environment();
		const std::optional<wire::LinkConfig> link_config = wire::read_link_config(environment);
		wire::forget_link_secrets();
		options.runtime.concordia_client_token = ingest::read_concordia_client_token(environment);
		config::forget_environment_variable(ingest::CONCORDIA_CLIENT_TOKEN_VARIABLE);
		genius = std::make_unique<runtime::GeniusRuntime>(std::move(options.runtime));
		server = std::make_unique<runtime::HttpTransport>(genius->app());
		port = server->listen(genius->config().port, genius->config().server.bind_host);
		//ポートを取れた = 同じ設定の genius は他に動いていない。取れないうちに閉じると、動いている方の run を落としてしまう
		(void)genius->close_interrupted_runs();
		link = open_service_link(link_config, *genius, options.service_link_name, err);
		//起動の途中の合図は OS の既定のまま (すぐ終わる)。受けるのは待ち受けてから (Node 版と同じ)
		if (!options.wait_for_stop) signal.emplace();
	} catch (const std::exception& error) {
		err << "[fatal] Genius startup failed: " << error.what() << std::endl;
		return 1;
	}
	err << listen_line(genius->config(), port) << std::endl;
	const std::string reason = signal ? signal->wait() : options.wait_for_stop(port);
	err << "[shutdown] " << reason << std::endl;
	try {
		//走っている ingest の run が終わるのを待つ
		runtime::close_server_and_runtime([&] {
			server->close();
			link.reset();
		}, [&] {
			genius->wait_for_idle();
			server.reset();
			genius.reset();
		});
	} catch (const std::exception& error) {
		err << "[fatal] Shutdown failed: " << error.what() << std::endl;
		return 1;
	}
	return 0;
}

}
