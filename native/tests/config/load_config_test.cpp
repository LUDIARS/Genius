// Domain: configuration
//test/config-loader.test.ts の移植 (ケース名は TS の it('…') と同じ)
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <portus/json.hpp>

#include "check.hpp"
#include "config/errors.hpp"
#include "config/load_config.hpp"
#include "config/service_version.hpp"
#include "config/source_resolution.hpp"
#include "temp_dir.hpp"

using gn::config::ConfigError;
using gn::config::fixed_environment;
using gn::config::load_config;
using gn::config::LoadConfigOptions;
using gn::config::resolve_configured_sources;
using gn::test::TempDir;
using portus::Json;

namespace {

Json valid_config() {
	return Json::object({
		{ "port", 4230 },
		{ "dataDir", "./data" },
		{ "embedding", Json::object({ { "baseUrl", "http://127.0.0.1:11434" }, { "model", "bge-m3" }, { "dim", 1024 } }) },
		{ "distill", Json::object({
			{ "backend", "claude-cli" },
			{ "model", "test-distill-model" },
			{ "sensitiveCheckModel", "test-sensitive-model" },
			{ "ollamaModel", "test-local-model" },
		}) },
		{ "sources", Json::object({
			{ "memoryDir", nullptr },
			{ "sessionLogsDir", nullptr },
			{ "channelArchivesDir", nullptr },
			{ "reviewDir", nullptr },
			{ "claudeProjectsDir", nullptr },
			{ "codexSessionsDir", nullptr },
			{ "memoriaBaseUrl", nullptr },
		}) },
	});
}

void write_text(const std::filesystem::path& path, const std::string& text) {
	std::ofstream out(path, std::ios::binary);
	out << text;
}

std::string write_config(const std::filesystem::path& directory, const Json& config = valid_config()) {
	const auto path = directory / "genius.config.json";
	write_text(path, config.dump());
	return path.string();
}

LoadConfigOptions at(const std::string& config_path, std::map<std::string, std::string> environment = {}) {
	LoadConfigOptions options;
	options.config_path = config_path;
	options.environment = fixed_environment(std::move(environment));
	return options;
}

std::string join(const std::filesystem::path& directory, const std::string& name) {
	return (directory / name).lexically_normal().string();
}

}

GN_TEST("fails with a copy instruction when only the example exists") {
	TempDir directory;
	write_text(directory.path() / "genius.config.example.json", "{}");
	LoadConfigOptions options;
	options.cwd = directory.path().string();
	options.environment = fixed_environment({});
	GN_CHECK_THROWS_WITH(load_config(options), ConfigError, "Copy genius.config.example.json to genius.config.json");
}

GN_TEST("applies documented environment overrides and resolves local paths") {
	TempDir directory;
	const auto config = load_config(at(write_config(directory.path()), {
		{ "GENIUS_PORT", "4321" },
		{ "GENIUS_DATA_DIR", "./runtime-data" },
		{ "GENIUS_EMBEDDING_NUM_GPU", "0" },
		{ "GENIUS_SOURCE_MEMORY_DIR", "./memory" },
	}));
	GN_CHECK_EQ(config.port, 4321);
	GN_CHECK_EQ(config.data_dir, join(directory.path(), "runtime-data"));
	GN_CHECK(config.embedding.num_gpu == std::optional<std::int64_t>(0));
	GN_CHECK(config.sources.memory_dir == std::optional<std::string>(join(directory.path(), "memory")));
}

GN_TEST("rejects invalid integer overrides instead of falling back") {
	TempDir directory;
	GN_CHECK_THROWS_WITH(load_config(at(write_config(directory.path()), { { "GENIUS_PORT", "4230x" } })), ConfigError, "GENIUS_PORT");
}

GN_TEST("keeps a config without a server section loopback-only") {
	TempDir directory;
	const auto config = load_config(at(write_config(directory.path())));
	GN_CHECK_EQ(config.server.bind_host, std::string("127.0.0.1"));
	GN_CHECK(config.server.allowed_origins.empty());
}

GN_TEST("publishes the listener and the declared origin when both are configured") {
	TempDir directory;
	Json config = valid_config();
	config.set("server", Json::object({ { "bindHost", "0.0.0.0" }, { "allowedOrigins", Json::array({ "https://genius.example.com" }) } }));
	const auto loaded = load_config(at(write_config(directory.path(), config)));
	GN_CHECK_EQ(loaded.server.bind_host, std::string("0.0.0.0"));
	GN_CHECK(loaded.server.allowed_origins == std::vector<std::string>{ "https://genius.example.com" });
}

GN_TEST("accepts the documented server overrides from the environment") {
	TempDir directory;
	const auto loaded = load_config(at(write_config(directory.path()), {
		{ "GENIUS_BIND_HOST", "0.0.0.0" },
		{ "GENIUS_ALLOWED_ORIGINS", "https://a.example.com, https://b.example.com" },
	}));
	GN_CHECK_EQ(loaded.server.bind_host, std::string("0.0.0.0"));
	GN_CHECK((loaded.server.allowed_origins == std::vector<std::string>{ "https://a.example.com", "https://b.example.com" }));
}

GN_TEST("rejects empty entries in the origin environment override") {
	TempDir directory;
	GN_CHECK_THROWS_WITH(
		load_config(at(write_config(directory.path()), { { "GENIUS_ALLOWED_ORIGINS", "https://a.example.com,,https://b.example.com" } })),
		ConfigError, "Invalid config");
}

GN_TEST("rejects an allowed origin that is not exactly an origin") {
	for (const char* origin : {
			 "https://genius.example.com/ui",
			 "https://genius.example.com\\ui",
			 "https://genius.example.com/%2e",
			 "https://genius.example.com/?from=config",
			 "https://genius.example.com/#fragment",
			 "https://user:pw@genius.example.com",
			 "genius.example.com",
			 "ftp://genius.example.com",
		 }) {
		TempDir directory;
		Json config = valid_config();
		config.set("server", Json::object({ { "bindHost", "127.0.0.1" }, { "allowedOrigins", Json::array({ origin }) } }));
		GN_CHECK_THROWS_WITH(load_config(at(write_config(directory.path(), config))), ConfigError, "server.allowedOrigins[0]");
	}
}

GN_TEST("rejects a non-loopback embedding URL") {
	TempDir directory;
	Json config = valid_config();
	config.set("embedding", Json::object({ { "baseUrl", "https://embedding.invalid" }, { "model", "bge-m3" }, { "dim", 1024 } }));
	GN_CHECK_THROWS_WITH(load_config(at(write_config(directory.path(), config))), ConfigError, "loopback host");
}

GN_TEST("rejects a non-loopback Memoria URL") {
	TempDir directory;
	Json config = valid_config();
	Json sources = config.at("sources");
	sources.set("memoriaBaseUrl", "https://memoria.invalid");
	config.set("sources", sources);
	GN_CHECK_THROWS_WITH(load_config(at(write_config(directory.path(), config))), ConfigError, "loopback host");
}

GN_TEST("applies the documented keep-alive override") {
	TempDir directory;
	const auto config = load_config(at(write_config(directory.path()), { { "GENIUS_EMBEDDING_KEEP_ALIVE", "30m" } }));
	GN_CHECK(config.embedding.keep_alive == std::optional<std::string>("30m"));
}

GN_TEST("defaults notify to disabled and honors the documented override") {
	TempDir a;
	const auto disabled = load_config(at(write_config(a.path())));
	GN_CHECK(!disabled.notify.concordia_base_url.has_value());

	TempDir b;
	const auto enabled = load_config(at(write_config(b.path()), { { "GENIUS_NOTIFY_CONCORDIA_BASE_URL", "http://127.0.0.1:14500" } }));
	GN_CHECK(enabled.notify.concordia_base_url == std::optional<std::string>("http://127.0.0.1:14500"));
}

GN_TEST("defaults the optional service sections when absent") {
	TempDir directory;
	const auto config = load_config(at(write_config(directory.path())));
	GN_CHECK((config.questions == gn::config::QuestionsConfig{ .enabled = true, .max_per_run = 5, .max_open = 20, .low_confidence_below = 0.5,
		.retrieval_miss_below = 0.5, .discord_enabled = true, .decider_discord_user_id = std::nullopt }));
	GN_CHECK((config.contradiction == gn::config::ContradictionConfig{ .situation_similarity_min = 0.85, .judgment_similarity_max = 0.5 }));
	GN_CHECK((config.query_log == gn::config::QueryLogConfig{ .enabled = true, .retention_days = 30 }));
	GN_CHECK((config.feedback == gn::config::FeedbackConfig{ .minimum_poor = 3, .poor_ratio = 0.6 }));
	GN_CHECK((config.card_group_cache == gn::config::CardGroupCacheConfig{ .hot_threshold = 2, .max_entries = 64 }));
	GN_CHECK((config.outcome == gn::config::OutcomeConfig{ .followup_enabled = true, .followup_delay_days = 14, .followup_window_days = 7, .max_per_run = 3,
		.lifelog = { .enabled = false, .model = "test-local-model", .max_evidence = 30, .min_similarity = 0.35 } }));
}

GN_TEST("leaves the Elegantia route disabled when the section is absent") {
	TempDir directory;
	const auto config = load_config(at(write_config(directory.path())));
	GN_CHECK((config.elegantia == gn::config::ElegantiaConfig{ .base_url = std::nullopt, .catalog_path = std::nullopt, .threshold = 0.7,
		.timeout_ms = 10'000, .max_per_run = 50 }));
}

GN_TEST("resolves the Elegantia port from the owning Excubitor catalog") {
	TempDir root;
	const auto genius_directory = root.path() / "Genius";
	std::filesystem::create_directories(genius_directory);
	std::filesystem::create_directories(root.path() / "Elegantia");
	write_text(root.path() / "Elegantia" / "excubitor.catalog.yaml",
		"services:\n  - code: elegantia\n    port: 17999\n    health:\n      url: http://127.0.0.1:1/x\n");
	Json config = valid_config();
	config.set("elegantia", Json::object({ { "enabled", true } }));
	const auto loaded = load_config(at(write_config(genius_directory, config)));
	GN_CHECK(loaded.elegantia.base_url == std::optional<std::string>("http://127.0.0.1:17999"));
	GN_CHECK(loaded.elegantia.catalog_path == std::optional<std::string>(join(root.path(), "Elegantia/excubitor.catalog.yaml")));
}

GN_TEST("fails fast when the Elegantia route is enabled but the catalog cannot resolve it") {
	TempDir directory;
	Json missing = valid_config();
	missing.set("elegantia", Json::object({ { "enabled", true }, { "catalogPath", "./absent.yaml" } }));
	GN_CHECK_THROWS_WITH(load_config(at(write_config(directory.path(), missing))), ConfigError, "Excubitor catalog was not found");

	write_text(directory.path() / "catalog.yaml", "services:\n  - code: other\n    port: 1\n");
	Json no_entry = valid_config();
	no_entry.set("elegantia", Json::object({ { "enabled", true }, { "catalogPath", "./catalog.yaml" } }));
	GN_CHECK_THROWS_WITH(load_config(at(write_config(directory.path(), no_entry))), ConfigError, "no service with code \"elegantia\"");

	Json with_port = valid_config();
	with_port.set("elegantia", Json::object({ { "enabled", true }, { "port", 17999 } }));
	GN_CHECK_THROWS_WITH(load_config(at(write_config(directory.path(), with_port))), ConfigError, "Invalid config");
}

GN_TEST("rejects invalid optional service values instead of falling back") {
	const std::vector<std::pair<const char*, Json>> cases = {
		{ "questions", Json::object({ { "maxPerRun", 0 } }) },
		{ "queryLog", Json::object({ { "retentionDays", -1 } }) },
		{ "feedback", Json::object({ { "minimumPoor", 0 }, { "poorRatio", 1.1 } }) },
		{ "outcome", Json::object({ { "followupDelayDays", 0 } }) },
		{ "cardGroupCache", Json::object({ { "hotThreshold", 0 }, { "maxEntries", 64 } }) },
	};
	for (const auto& [section, value] : cases) {
		TempDir directory;
		Json config = valid_config();
		config.set(section, value);
		GN_CHECK_THROWS_WITH(load_config(at(write_config(directory.path(), config))), ConfigError, "Invalid config");
	}
}

GN_TEST("rejects a non-loopback Concordia notify URL") {
	TempDir directory;
	Json config = valid_config();
	config.set("notify", Json::object({ { "concordiaBaseUrl", "https://concordia.invalid" } }));
	GN_CHECK_THROWS_WITH(load_config(at(write_config(directory.path(), config))), ConfigError, "loopback host");
}

GN_TEST("allows null sources at load and fails only when selected") {
	TempDir directory;
	const auto config = load_config(at(write_config(directory.path())));
	GN_CHECK(!config.embedding.num_gpu.has_value());
	GN_CHECK(!config.embedding.keep_alive.has_value());
	const std::vector<std::string> memory{ "memory" };
	GN_CHECK_THROWS_WITH(resolve_configured_sources(config, memory, false), ConfigError, "memoryDir is null");
	GN_CHECK((resolve_configured_sources(config, memory, true) == gn::config::SourceResolution{ {}, { "memory" } }));
}

//--- ここから C++ 版で足したケース (TS には無いが、移植で崩れやすい所) ---

GN_TEST("reads outcome.lifelog, off by default, and accepts no backend but the local Ollama") {
	TempDir directory;
	const auto defaults = load_config(at(write_config(directory.path()))).outcome.lifelog;
	GN_CHECK(defaults == (gn::config::OutcomeLifelogConfig{ .enabled = false, .model = "test-local-model", .max_evidence = 30, .min_similarity = 0.35 }));

	Json config = valid_config();
	config.set("outcome", Json::object({ { "lifelog", Json::object({ { "enabled", true }, { "backend", "ollama" }, { "model", "judge" }, { "maxEvidence", 5 }, { "minSimilarity", 0.5 } }) } }));
	const auto outcome = load_config(at(write_config(directory.path(), config))).outcome;
	GN_CHECK(outcome.lifelog == (gn::config::OutcomeLifelogConfig{ .enabled = true, .model = "judge", .max_evidence = 5, .min_similarity = 0.5 }));
	GN_CHECK_EQ(outcome.followup_delay_days, std::int64_t{ 14 });

	config.set("outcome", Json::object({ { "lifelog", Json::object({ { "enabled", true }, { "backend", "claude-cli" } }) } }));
	GN_CHECK_THROWS_WITH(load_config(at(write_config(directory.path(), config))), ConfigError, "outcome.lifelog");
}

GN_TEST("rejects unknown keys and wrong types, reporting every issue at once") {
	TempDir directory;
	Json config = valid_config();
	config.set("unknownTopLevel", true);
	config.set("port", "4230");
	Json embedding = config.at("embedding");
	embedding.set("dim", 768);
	config.set("embedding", embedding);
	try {
		(void)load_config(at(write_config(directory.path(), config)));
		throw gn::test::Failure("expected ConfigError");
	} catch (const ConfigError& error) {
		const std::string message = error.what();
		GN_CHECK(message.find("Invalid config") != std::string::npos);
		GN_CHECK(message.find("unknownTopLevel") != std::string::npos);
		GN_CHECK(message.find("→ at port") != std::string::npos);
		GN_CHECK(message.find("→ at embedding.dim") != std::string::npos);
	}
}

GN_TEST("trims strings, normalizes loopback URLs and keeps absolute paths as written") {
	TempDir directory;
	Json config = valid_config();
	config.set("dataDir", "  /var/lib/../lib/genius-data  ");
	config.set("embedding", Json::object({ { "baseUrl", " HTTP://LOCALHOST:80/api/ " }, { "model", " bge-m3 " }, { "dim", 1024 } }));
	config.set("notify", Json::object({ { "concordiaBaseUrl", "http://[::1]:14500/" } }));
	const auto loaded = load_config(at(write_config(directory.path(), config)));
	//Node 版の isAbsolute(value) ? value : resolve(...) と同じく、絶対パスは畳まない
	GN_CHECK_EQ(loaded.data_dir, std::string("/var/lib/../lib/genius-data"));
	GN_CHECK_EQ(loaded.embedding.base_url, std::string("http://localhost/api"));
	GN_CHECK_EQ(loaded.embedding.model, std::string("bge-m3"));
	GN_CHECK(loaded.notify.concordia_base_url == std::optional<std::string>("http://[::1]:14500"));
}

GN_TEST("rejects empty and malformed environment values instead of ignoring them") {
	TempDir directory;
	const auto path = write_config(directory.path());
	GN_CHECK_THROWS_WITH(load_config(at(path, { { "GENIUS_DATA_DIR", "   " } })), ConfigError, "GENIUS_DATA_DIR must not be empty");
	GN_CHECK_THROWS_WITH(load_config(at(path, { { "GENIUS_PORT", "99999999999999999999" } })), ConfigError, "safe integer");
	GN_CHECK_THROWS_WITH(load_config(at(path, { { "GENIUS_CLASSIFIER_CONTRADICTION_THRESHOLD", "1" } })), ConfigError, "strictly between 0 and 1");
	GN_CHECK_THROWS_WITH(load_config(at(path, { { "GENIUS_DISTILL_BACKEND", "stub" } })), ConfigError, "Invalid config");
	const auto loaded = load_config(at(path, { { "GENIUS_CLASSIFIER_CONTRADICTION_THRESHOLD", "+.25" }, { "GENIUS_CLASSIFIER_TIMEOUT_MS", "2500" } }));
	GN_CHECK_EQ(loaded.classifier.contradiction_threshold, 0.25);
	GN_CHECK_EQ(loaded.classifier.timeout_ms, std::int64_t{ 2500 });
}

GN_TEST("版は Excubitor が渡した値を先に使い、空白だけの値は無いものとして unknown まで落とす") {
	using gn::config::resolve_service_version;
	GN_CHECK_EQ(resolve_service_version(fixed_environment({ { "EXCUBITOR_SERVICE_VERSION", " 1.2.3 " }, { "GENIUS_SERVICE_VERSION", "9" } })), std::string("1.2.3"));
	GN_CHECK_EQ(resolve_service_version(fixed_environment({ { "EXCUBITOR_SERVICE_VERSION", " " }, { "GENIUS_SERVICE_VERSION", "9" } })), std::string("9"));
	GN_CHECK_EQ(resolve_service_version(fixed_environment({})), std::string("unknown"));
}

GN_TEST("reports an unparsable or non-object config file") {
	TempDir directory;
	write_text(directory.path() / "genius.config.json", "{\"port\": 4230,");
	GN_CHECK_THROWS_WITH(load_config(at((directory.path() / "genius.config.json").string())), ConfigError, "Failed to parse config file");
	write_text(directory.path() / "genius.config.json", "[]");
	GN_CHECK_THROWS_WITH(load_config(at((directory.path() / "genius.config.json").string())), ConfigError, "Config root must be an object");
}

GN_TEST_MAIN()
