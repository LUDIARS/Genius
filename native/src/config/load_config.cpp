// Domain: configuration
#include "config/load_config.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <portus/json.hpp>

#include "config/config_schema.hpp"
#include "config/elegantia_resolution.hpp"
#include "config/environment_overrides.hpp"
#include "config/errors.hpp"
#include "config/loopback_url.hpp"
#include "config/paths.hpp"

namespace gn::config {
namespace {

bool file_exists(const std::string& path) {
	std::error_code error;
	const bool exists = std::filesystem::exists(path, error);
	if (error) throw ConfigError("Failed to check config file: " + path + ": " + error.message());
	return exists;
}

ConfigError missing_config_error(const std::string& config_path) {
	const std::string example_path = resolve_path(parent_directory(config_path), { "genius.config.example.json" });
	const std::string example_note = file_exists(example_path) ? "Example found at " + example_path + ". " : "";
	return ConfigError("Required config file not found: " + config_path + ". " + example_note +
		"Copy genius.config.example.json to genius.config.json and configure local sources.");
}

std::string read_file(const std::string& path) {
	std::ifstream in(path, std::ios::binary);
	if (!in) throw ConfigError("Failed to read config file: " + path);
	std::ostringstream text;
	text << in.rdbuf();
	if (in.bad()) throw ConfigError("Failed to read config file: " + path);
	return text.str();
}

std::optional<std::string> resolve_optional_location(const std::optional<std::string>& value, const std::string& directory) {
	if (!value) return std::nullopt;
	return resolve_from(directory, *value);
}

SourceConfig resolve_source_locations(const SourceConfig& sources, const std::string& directory) {
	SourceConfig out;
	out.memory_dir = resolve_optional_location(sources.memory_dir, directory);
	out.session_logs_dir = resolve_optional_location(sources.session_logs_dir, directory);
	out.channel_archives_dir = resolve_optional_location(sources.channel_archives_dir, directory);
	out.review_dir = resolve_optional_location(sources.review_dir, directory);
	out.claude_projects_dir = resolve_optional_location(sources.claude_projects_dir, directory);
	out.codex_sessions_dir = resolve_optional_location(sources.codex_sessions_dir, directory);
	if (sources.memoria_base_url) out.memoria_base_url = normalize_loopback_http_url(*sources.memoria_base_url, "sources.memoriaBaseUrl");
	return out;
}

}

LoadedGeniusConfig load_config(const LoadConfigOptions& options) {
	const std::string cwd = options.cwd ? *options.cwd : std::filesystem::current_path().string();
	const std::string config_path = options.config_path ? resolve_path(*options.config_path) : resolve_path(cwd, { "genius.config.json" });
	if (!file_exists(config_path)) throw missing_config_error(config_path);

	portus::Json decoded;
	try {
		decoded = portus::Json::parse(read_file(config_path));
	} catch (const portus::JsonError& error) {
		throw ConfigError("Failed to parse config file: " + config_path + " (" + error.what() + ")");
	}
	if (!decoded.is_object()) throw ConfigError("Config root must be an object: " + config_path);

	const EnvironmentLookup environment = options.environment ? options.environment : process_environment();
	const portus::Json overridden = apply_environment_overrides(decoded, environment);
	ParsedConfig parsed = parse_config(overridden, config_path);

	const std::string config_directory = parent_directory(config_path);
	LoadedGeniusConfig loaded;
	static_cast<GeniusConfig&>(loaded) = std::move(parsed.config);
	loaded.data_dir = resolve_from(config_directory, loaded.data_dir);
	loaded.embedding.base_url = normalize_loopback_http_url(loaded.embedding.base_url, "embedding.baseUrl");
	loaded.sources = resolve_source_locations(loaded.sources, config_directory);
	if (loaded.notify.concordia_base_url) {
		loaded.notify.concordia_base_url = normalize_loopback_http_url(*loaded.notify.concordia_base_url, "notify.concordiaBaseUrl");
	}
	loaded.elegantia = resolve_elegantia_config(parsed.elegantia, config_path);
	loaded.config_path = config_path;
	return loaded;
}

}
