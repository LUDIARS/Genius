// Domain: service-link
#include "wire/link_config.hpp"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <string_view>

#include "text/js_string.hpp"

namespace gn::wire {
namespace {

constexpr const char* KEY = "GENIUS_SERVICE_LINK_KEY";
constexpr const char* CLIENT_SECRET = "GENIUS_CERNERE_CLIENT_SECRET";
constexpr std::size_t MAX_CERNERE_KEYS = 2;

bool is_fingerprint(std::string_view text) {
	return text.size() == 64 && std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::vector<std::string> read_fingerprints(const std::string& text) {
	std::vector<std::string> out;
	for (std::size_t begin = 0; begin <= text.size();) {
		const std::size_t end = std::min(text.find(',', begin), text.size());
		out.push_back(text::js_trim(text.substr(begin, end - begin)));
		begin = end + 1;
	}
	const bool valid = out.size() <= MAX_CERNERE_KEYS && std::ranges::all_of(out, is_fingerprint);
	if (!valid) throw std::runtime_error("GENIUS_SERVICE_LINK_CERNERE_KEYS must be one or two SHA-256 fingerprints (64 lowercase hex digits), separated by a comma");
	return out;
}

//1 行にしか書けない所に置いた PEM は、改行を \\n と書いてある
std::string with_line_breaks(std::string text) {
	for (std::size_t at = 0; (at = text.find("\\n", at)) != std::string::npos; ++at) text.replace(at, 2, "\n");
	return text;
}

void remove_variable(const char* name) {
#ifdef _WIN32
	(void)_putenv_s(name, "");
#else
	(void)unsetenv(name);
#endif
}

}

std::optional<LinkConfig> read_link_config(const config::EnvironmentLookup& environment) {
	const std::string open = environment("GENIUS_SERVICE_LINK").value_or("0");
	if (open == "0") return std::nullopt;
	if (open != "1") throw std::runtime_error("GENIUS_SERVICE_LINK must be 1 or 0");
	const auto required = [&](const char* name) {
		std::string value = environment(name).value_or("");
		if (value.empty()) throw std::runtime_error(std::string("GENIUS_SERVICE_LINK=1 requires ") + name);
		return value;
	};
	LinkConfig out;
	out.private_key_pem = with_line_breaks(required(KEY));
	out.cernere_keys = read_fingerprints(required("GENIUS_SERVICE_LINK_CERNERE_KEYS"));
	out.cernere_url = environment("GENIUS_SERVICE_LINK_CERNERE_URL").value_or("");
	if (!out.cernere_url.empty() && !out.cernere_url.starts_with("wss://")) {
		throw std::runtime_error("GENIUS_SERVICE_LINK_CERNERE_URL must be a wss:// URL");
	}
	out.client_id = required("GENIUS_CERNERE_CLIENT_ID");
	out.client_secret = required(CLIENT_SECRET);
	return out;
}

void forget_link_secrets() {
	remove_variable(KEY);
	remove_variable(CLIENT_SECRET);
}

}
