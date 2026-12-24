// Domain: http-api
#include "client/base_url.hpp"

#include <algorithm>
#include <charconv>

#include "config/errors.hpp"
#include "config/http_url.hpp"
#include "text/js_string.hpp"

namespace gn::client {
namespace {

constexpr std::string_view LABEL = "Genius base URL";

config::HttpUrl parse(std::string_view value) {
	try {
		return config::parse_http_url(value, LABEL);
	} catch (const config::ConfigError& error) {
		//スキームは読めたが http でも https でもない
		if (std::string_view(error.what()).ends_with("must use http or https")) throw BaseUrlError(std::string(LABEL) + " must use http");
		throw BaseUrlError("Invalid " + std::string(LABEL) + ": " + std::string(value));
	}
}

bool is_loopback(const std::string& host) { return host == "127.0.0.1" || host == "localhost" || host == "[::1]"; }

int parse_port(const std::string& raw) {
	if (!std::ranges::all_of(raw, [](char c) { return c >= '0' && c <= '9'; })) throw BaseUrlError("GENIUS_PORT must be an integer, received " + raw);
	int port = 0;
	const auto [end, code] = std::from_chars(raw.data(), raw.data() + raw.size(), port);
	if (code != std::errc{} || end != raw.data() + raw.size() || port < 1 || port > 65'535) {
		throw BaseUrlError("GENIUS_PORT must be between 1 and 65535, received " + raw);
	}
	return port;
}

}

std::string normalize_loopback_base_url(std::string_view value) {
	const config::HttpUrl url = parse(value);
	const std::string label(LABEL);
	if (url.scheme != "http") throw BaseUrlError(label + " must use http");
	if (!is_loopback(url.host)) throw BaseUrlError(label + " must be loopback-only, received host " + url.host);
	if (!url.userinfo.empty()) throw BaseUrlError(label + " must not contain credentials");
	if (url.path != "/" || url.has_query || url.has_fragment) throw BaseUrlError(label + " must contain only scheme, loopback host, and port");
	return url.origin();
}

std::string resolve_genius_base_url(const config::EnvironmentLookup& environment, std::optional<int> configured_port) {
	if (const auto explicit_url = environment("GENIUS_BASE_URL")) {
		const std::string trimmed = text::js_trim(*explicit_url);
		if (trimmed.empty()) throw BaseUrlError("GENIUS_BASE_URL must not be empty");
		return normalize_loopback_base_url(trimmed);
	}
	std::string raw_port;
	if (const auto port = environment("GENIUS_PORT")) {
		raw_port = text::js_trim(*port);
	} else if (configured_port) {
		raw_port = std::to_string(*configured_port);
	}
	if (raw_port.empty()) throw BaseUrlError("Genius port is unavailable; load genius.config.json or set an explicit override");
	return "http://127.0.0.1:" + std::to_string(parse_port(raw_port));
}

}
