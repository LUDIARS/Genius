// Domain: configuration
#include "config/source_resolution.hpp"

#include <stdexcept>
#include <string>

#include "config/errors.hpp"

namespace gn::config {
namespace {

std::string_view config_key_of(std::string_view source) {
	for (const auto& [name, key] : SOURCE_CONFIG_KEYS) if (name == source) return key;
	throw std::invalid_argument("unknown source name: " + std::string(source));
}

}

const std::optional<std::string>& SourceConfig::by_key(std::string_view key) const {
	if (key == "memoryDir") return memory_dir;
	if (key == "sessionLogsDir") return session_logs_dir;
	if (key == "channelArchivesDir") return channel_archives_dir;
	if (key == "reviewDir") return review_dir;
	if (key == "memoriaBaseUrl") return memoria_base_url;
	if (key == "claudeProjectsDir") return claude_projects_dir;
	if (key == "codexSessionsDir") return codex_sessions_dir;
	throw std::invalid_argument("unknown source config key: " + std::string(key));
}

SourceResolution resolve_configured_sources(const GeniusConfig& config, std::span<const std::string> requested, bool allow_missing) {
	SourceResolution resolution;
	for (const auto& name : requested) {
		const std::string_view config_key = config_key_of(name);
		const auto& location = config.sources.by_key(config_key);
		if (!location) {
			if (!allow_missing) {
				throw ConfigError("Source \"" + name + "\" is not configured (" + std::string(config_key) + " is null). " +
					"Set it in genius.config.json or pass --allow-missing.");
			}
			resolution.skipped.push_back(name);
			continue;
		}
		resolution.configured.push_back({ name, *location });
	}
	return resolution;
}

}
