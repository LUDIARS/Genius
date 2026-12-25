// Domain: cli-and-eval
//@spec Genius API / 設定 / CLI
#include "commands/serve_command.hpp"

#include <exception>
#include <memory>
#include <optional>
#include <utility>

#include "json/stringify.hpp"
#include "runtime/http_transport.hpp"
#include "runtime/shutdown_resources.hpp"
#include "runtime/stop_signal.hpp"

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

}

int run_serve_command(ServeOptions options, std::ostream& err) {
	std::unique_ptr<runtime::GeniusRuntime> genius;
	std::unique_ptr<runtime::HttpTransport> server;
	std::optional<runtime::StopSignal> signal;
	int port = 0;
	try {
		genius = std::make_unique<runtime::GeniusRuntime>(std::move(options.runtime));
		server = std::make_unique<runtime::HttpTransport>(genius->app());
		port = server->listen(genius->config().port, genius->config().server.bind_host);
		//ポートを取れた = 同じ設定の genius は他に動いていない。取れないうちに閉じると、動いている方の run を落としてしまう
		(void)genius->close_interrupted_runs();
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
		runtime::close_server_and_runtime([&] { server->close(); }, [&] {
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
