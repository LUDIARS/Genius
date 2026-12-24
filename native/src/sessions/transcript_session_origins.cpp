// Domain: session-discard
#include "sessions/transcript_session_origins.hpp"

#include <utility>

namespace gn::sessions {

TranscriptSessionOrigins::TranscriptSessionOrigins(std::map<std::string, TranscriptSessionPort> ports) : ports_(std::move(ports)) {}

std::optional<std::string> TranscriptSessionOrigins::session_id_for_source_ref(const std::string& source_ref) {
	const std::size_t separator = source_ref.find(':');
	if (separator == std::string::npos || separator == 0) return std::nullopt;
	const auto port = ports_.find(source_ref.substr(0, separator));
	if (port == ports_.end() || !port->second) return std::nullopt;
	const std::size_t anchor = source_ref.find('#', separator + 1);
	const std::string locator = source_ref.substr(separator + 1, anchor == std::string::npos ? std::string::npos : anchor - separator - 1);
	if (locator.empty()) return std::nullopt;
	return port->second(locator);
}

}
