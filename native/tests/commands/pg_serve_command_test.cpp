// Domain: cli-and-eval
//genius serve を通しで動かす: 本物の設定ファイル・PostgreSQL・ソケット。Ollama だけは偽物のサーバ (差し替えた fetch) と偽物の LLM
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include <portus/net.hpp>
#include <portus/socket.hpp>

#include "check.hpp"
#include "commands/serve_command.hpp"
#include "ingest/pg_ingest_run_store.hpp"
#include "pg_migrated_session.hpp"
#include "runtime/genius_runtime_fixture.hpp"

using namespace gn;

namespace {

int free_port() {
	const portus::Listener listener = portus::listen_tcp("127.0.0.1", 0);
	portus::close_socket(listener.fd);
	return listener.port;
}

}

GN_TEST("待ち受けて /healthz と /readyz に答え、合図で閉じて 0 を返す") {
	const test::TestSchema schema;
	const int port = free_port();
	const test::Installation installation("bge-m3", test::SOURCES_NONE, port);
	test::Warnings warnings;
	std::ostringstream err;
	int health = 0;
	std::string identity;
	std::string ready;
	commands::ServeOptions options;
	options.runtime = test::options_for(installation, schema, test::ollama(), warnings);
	options.runtime.config.environment = config::fixed_environment({ { "EXCUBITOR_SERVICE_VERSION", "2.0.0+abc1234" } });
	options.wait_for_stop = [&](int listening) {
		const std::string base = "http://127.0.0.1:" + std::to_string(listening);
		health = portus::fetch(base + "/healthz").status;
		identity = portus::fetch(base + "/api/health").body;
		ready = portus::fetch(base + "/readyz").body;
		return std::string("SIGTERM");
	};
	GN_CHECK_EQ(commands::run_serve_command(std::move(options), err), 0);
	GN_CHECK_EQ(health, 200);
	GN_CHECK_EQ(identity, std::string(R"({"ok":true,"service":"genius","version":"2.0.0+abc1234"})"));
	GN_CHECK_EQ(ready, std::string(R"({"ok":true,"model":"bge-m3","cards":0,"ollama":true,"buildStale":false})"));
	GN_CHECK_EQ(err.str(), "[listen] \"127.0.0.1\":" + std::to_string(port) + "\n[shutdown] SIGTERM\n");
}

GN_TEST("前に落ちたときの run は、ポートを取れたら閉じ、取れなければ触らない") {
	const test::TestSchema schema;
	const auto pool = test::PgMigratedSession::migrated_pool(schema);
	ingest::PgIngestRunStore runs(*pool, { .clock = {}, .id_factory = [] { return std::string("LEFT"); } });
	runs.create({ "memory" });
	const portus::Listener taken = portus::listen_tcp("127.0.0.1", 0);
	test::Warnings warnings;
	std::ostringstream err;
	const auto serve = [&](int port) {
		const test::Installation installation("bge-m3", test::SOURCES_NONE, port);
		commands::ServeOptions options;
		options.runtime = test::options_for(installation, schema, test::ollama(), warnings);
		options.wait_for_stop = [](int) { return std::string("SIGTERM"); };
		return commands::run_serve_command(std::move(options), err);
	};
	GN_CHECK_EQ(serve(taken.port), 1);
	GN_CHECK_EQ(runs.get("LEFT")->status, std::string("running"));
	portus::close_socket(taken.fd);
	GN_CHECK_EQ(serve(free_port()), 0);
	GN_CHECK_EQ(runs.get("LEFT")->status, std::string("failed"));
	GN_CHECK(warnings.joined().contains("Ingest run LEFT was left running by an earlier process"));
}

GN_TEST("ポートが取れなければ起動に失敗して 1 を返す") {
	const test::TestSchema schema;
	const portus::Listener taken = portus::listen_tcp("127.0.0.1", 0);
	const test::Installation installation("bge-m3", test::SOURCES_NONE, taken.port);
	test::Warnings warnings;
	std::ostringstream err;
	commands::ServeOptions options;
	options.runtime = test::options_for(installation, schema, test::ollama(), warnings);
	options.wait_for_stop = [](int) -> std::string { throw std::logic_error("must not listen"); };
	const int code = commands::run_serve_command(std::move(options), err);
	portus::close_socket(taken.fd);
	GN_CHECK_EQ(code, 1);
	GN_CHECK(err.str().starts_with("[fatal] Genius startup failed: cannot listen on 127.0.0.1:"));
}

GN_TEST("設定ファイルが無ければ写し方を添えて 1 を返す") {
	const test::TempDir directory;
	std::ostringstream err;
	commands::ServeOptions options;
	options.runtime.config.cwd = directory.path().string();
	options.runtime.config.environment = config::fixed_environment({});
	GN_CHECK_EQ(commands::run_serve_command(std::move(options), err), 1);
	GN_CHECK(err.str().contains("[fatal] Genius startup failed: "));
	GN_CHECK(err.str().contains("genius.config.example.json"));
}

GN_TEST_MAIN()
