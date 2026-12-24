// Domain: cli-and-eval
//genius migrate (src/db/migrate-cli.ts の移植) のテスト
//  TS の test/config-missing-cli.test.ts はプロセスを起こして確かめる。同じ確認を実行ファイルに対しても
//  ctest (gn.commands.migrate_cli_missing_config) で行い、ここでは関数として振る舞いを確かめる
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <portus/json.hpp>

#include "check.hpp"
#include "commands/migrate_command.hpp"
#include "temp_dir.hpp"

using gn::commands::run_migrate_command;
using gn::config::fixed_environment;
using gn::config::LoadConfigOptions;
using gn::test::TempDir;

namespace {

void write_text(const std::filesystem::path& path, const std::string& text) {
	std::ofstream out(path, std::ios::binary);
	out << text;
}

const char* VALID_CONFIG = R"({
	"port": 4230,
	"dataDir": "./data",
	"embedding": { "baseUrl": "http://127.0.0.1:11434", "model": "bge-m3", "dim": 1024 },
	"distill": { "backend": "claude-cli", "model": "m", "sensitiveCheckModel": "s", "ollamaModel": "o" },
	"sources": { "memoryDir": null, "sessionLogsDir": null, "channelArchivesDir": null, "reviewDir": null,
		"claudeProjectsDir": null, "codexSessionsDir": null, "memoriaBaseUrl": null }
})";

LoadConfigOptions in_directory(const TempDir& directory) {
	LoadConfigOptions options;
	options.cwd = directory.path().string();
	options.environment = fixed_environment({});
	return options;
}

}

GN_TEST("exits nonzero and prints copy instructions to stderr") {
	TempDir directory;
	write_text(directory.path() / "genius.config.example.json", "{}");
	std::ostringstream out, err;
	GN_CHECK(run_migrate_command(in_directory(directory), out, err) != 0);
	GN_CHECK_EQ(out.str(), std::string());
	GN_CHECK(err.str().find("Copy genius.config.example.json to genius.config.json") != std::string::npos);
	GN_CHECK(err.str().find("Genius migration failed: ") == 0);
}

//--- C++ 版で足したケース ---

GN_TEST("applies every migration once, prints the result as one JSON line, then reports none") {
	TempDir directory;
	write_text(directory.path() / "genius.config.json", VALID_CONFIG);
	const std::string database = (directory.path() / "data" / "genius.db").lexically_normal().string();

	std::ostringstream first, first_err;
	GN_CHECK_EQ(run_migrate_command(in_directory(directory), first, first_err), 0);
	GN_CHECK_EQ(first_err.str(), std::string());
	GN_CHECK_EQ(first.str(), portus::Json::object({ { "database", database },
		{ "appliedMigrations", portus::Json::array({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 }) } }).dump() + "\n");
	GN_CHECK(std::filesystem::exists(database));

	std::ostringstream second, second_err;
	GN_CHECK_EQ(run_migrate_command(in_directory(directory), second, second_err), 0);
	GN_CHECK_EQ(second.str(), "{\"database\":" + portus::json_quote(database) + ",\"appliedMigrations\":[]}\n");
}

GN_TEST("reports an invalid config without touching the data directory") {
	TempDir directory;
	write_text(directory.path() / "genius.config.json", R"({"port": 4230})");
	std::ostringstream out, err;
	GN_CHECK(run_migrate_command(in_directory(directory), out, err) != 0);
	GN_CHECK_EQ(out.str(), std::string());
	GN_CHECK(err.str().find("Invalid config") != std::string::npos);
	GN_CHECK(!std::filesystem::exists(directory.path() / "data"));
}

GN_TEST_MAIN()
