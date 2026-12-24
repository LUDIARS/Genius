// Domain: configuration
#include "config/elegantia_resolution.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "config/errors.hpp"
#include "config/paths.hpp"
#include "elegantia/catalog_port.hpp"

namespace gn::config {

ElegantiaConfig resolve_elegantia_config(const RawElegantiaConfig& raw, const std::string& config_path) {
	ElegantiaConfig resolved;
	resolved.threshold = raw.threshold;
	resolved.timeout_ms = raw.timeout_ms;
	resolved.max_per_run = raw.max_per_run;
	if (!raw.enabled) return resolved;

	const std::string config_directory = parent_directory(config_path);
	const std::string catalog_path = raw.catalog_path
		? resolve_from(config_directory, *raw.catalog_path)
		: resolve_path(config_directory, { "..", "Elegantia", "excubitor.catalog.yaml" });

	std::error_code exists_error;
	const bool exists = std::filesystem::exists(catalog_path, exists_error);
	if (exists_error) {
		throw ConfigError("Failed to check the Excubitor catalog: " + catalog_path + ": " + exists_error.message());
	}
	if (!exists) {
		throw ConfigError("elegantia.enabled is true but the Excubitor catalog was not found: " + catalog_path);
	}
	std::ifstream in(catalog_path, std::ios::binary);
	std::ostringstream text;
	if (in) text << in.rdbuf();
	if (!in || in.bad()) throw ConfigError("Failed to read Excubitor catalog: " + catalog_path);

	int port = 0;
	try {
		port = elegantia::catalog_service_port(text.str(), ELEGANTIA_SERVICE_CODE);
	} catch (const ConfigError& error) {
		throw ConfigError(std::string(error.what()) + " (" + catalog_path + ")");
	}
	resolved.base_url = "http://127.0.0.1:" + std::to_string(port);
	resolved.catalog_path = catalog_path;
	return resolved;
}

}
