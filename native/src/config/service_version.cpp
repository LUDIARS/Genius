// Domain: configuration
#include "config/service_version.hpp"

namespace gn::config {

std::string resolve_service_version(const EnvironmentLookup& environment) {
	constexpr const char* WHITESPACE = " \t\r\n";
	for (const char* name : { "EXCUBITOR_SERVICE_VERSION", "GENIUS_SERVICE_VERSION" }) {
		const std::string value = environment(name).value_or("");
		const std::size_t begin = value.find_first_not_of(WHITESPACE);
		if (begin == std::string::npos) continue;
		return value.substr(begin, value.find_last_not_of(WHITESPACE) - begin + 1);
	}
	return "unknown";
}

}
