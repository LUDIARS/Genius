// Domain: configuration
#include "config/loopback_url.hpp"

#include <array>
#include <string>

#include "config/errors.hpp"

namespace gn::config {
namespace {

constexpr std::array<std::string_view, 3> LOOPBACK_HOSTS{ "127.0.0.1", "localhost", "[::1]" };

bool is_loopback_host(std::string_view host) {
	for (const auto candidate : LOOPBACK_HOSTS) if (host == candidate) return true;
	return false;
}

}

HttpUrl assert_loopback_http_url(std::string_view value, std::string_view label) {
	HttpUrl url = parse_http_url(value, label);
	const std::string name(label);
	if (!is_loopback_host(url.host)) throw ConfigError(name + " must target a loopback host");
	if (!url.userinfo.empty()) throw ConfigError(name + " must not contain credentials");
	if (url.has_query || url.has_fragment) throw ConfigError(name + " must not contain a query or fragment");
	return url;
}

bool is_loopback_origin(std::string_view value) {
	try {
		assert_loopback_http_url(value, "Origin");
		return true;
	} catch (const ConfigError&) {
		//不正な Origin は「loopback でない」の意味 (TS 版と同じ)。要求は呼び出し側が明示的に断る
		return false;
	}
}

std::string normalize_loopback_http_url(std::string_view value, std::string_view label) {
	std::string href = assert_loopback_http_url(value, label).href();
	if (!href.empty() && href.back() == '/') href.pop_back();
	return href;
}

}
