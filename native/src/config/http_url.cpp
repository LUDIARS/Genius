// Domain: configuration
#include "config/http_url.hpp"

#include <cctype>
#include <string>

#include "config/errors.hpp"
#include "text/ascii_integer.hpp"

namespace gn::config {
namespace {

std::string lower(std::string_view text) {
	std::string out(text);
	for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return out;
}

bool is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_hex(char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

[[noreturn]] void not_absolute(std::string_view label) {
	throw ConfigError(std::string(label) + " must be an absolute URL");
}

//WHATWG なら受ける (書き換えて) かもしれないが、C++ 版では受けない形
[[noreturn]] void unsupported(std::string_view label, std::string_view why) {
	throw ConfigError(std::string(label) + " must be a plain absolute URL (scheme://host[:port][/path]): " + std::string(why));
}

//パスに置いてよい文字。WHATWG がそのまま残すものに限る (% 符号化が要る文字は受けない)
bool is_path_char(char c) {
	if (is_alpha(c) || is_digit(c)) return true;
	switch (c) {
	case '-': case '.': case '_': case '~':
	case '!': case '$': case '&': case '\'': case '(': case ')': case '*': case '+': case ',': case ';': case '=':
	case ':': case '@': case '/': case '%':
		return true;
	default:
		return false;
	}
}

//"." / ".." と、その % 符号化 (WHATWG はこれらを解決して消す)
bool is_dot_segment(std::string_view segment) {
	const std::string s = lower(segment);
	return s == "." || s == ".." || s == "%2e" || s == ".%2e" || s == "%2e." || s == "%2e%2e";
}

//0〜255 の 10 進 (先頭 0 なし)
bool is_ipv4_part(std::string_view part) {
	if (part.empty() || part.size() > 3) return false;
	for (const char c : part) if (!is_digit(c)) return false;
	if (part.size() > 1 && part[0] == '0') return false;
	return text::parse_ascii_integer<int>(part).value_or(256) <= 255;
}

bool is_canonical_ipv4(std::string_view host) {
	int parts = 0;
	std::size_t start = 0;
	for (;;) {
		const std::size_t dot = host.find('.', start);
		const std::string_view part = host.substr(start, dot == std::string_view::npos ? std::string_view::npos : dot - start);
		if (!is_ipv4_part(part)) return false;
		++parts;
		if (dot == std::string_view::npos) break;
		start = dot + 1;
	}
	return parts == 4;
}

//WHATWG は最後のラベルが数字 (や 0x…) のホストを IPv4 として読み替える。C++ 版は正準の 4 つ組だけを受ける
bool looks_numeric(std::string_view host) {
	if (!host.empty() && host.back() == '.') host.remove_suffix(1);	//WHATWG は末尾の "." を 1 つ落として IPv4 と読む
	std::string_view last = host;
	const std::size_t dot = host.rfind('.');
	if (dot != std::string_view::npos) last = host.substr(dot + 1);
	if (last.empty()) return false;
	if (last.size() >= 2 && last[0] == '0' && (last[1] == 'x' || last[1] == 'X')) return true;
	for (const char c : last) if (!is_digit(c)) return false;
	return true;
}

std::string parse_host(std::string_view raw, std::string_view label) {
	if (raw.empty()) not_absolute(label);
	if (raw.front() == '[') {
		//IPv6 は WHATWG が圧縮表記に直す。C++ 版は既に正準な "::1" だけを受ける
		if (lower(raw) != "[::1]") unsupported(label, "only [::1] is accepted as an IPv6 host");
		return "[::1]";
	}
	const std::string host = lower(raw);
	for (const char c : host) {
		if (!(is_alpha(c) || is_digit(c) || c == '-' || c == '.' || c == '_')) {
			unsupported(label, "the host may contain only ASCII letters, digits, '-', '_' and '.'");
		}
	}
	if (host.find("..") != std::string::npos || host.front() == '.') unsupported(label, "the host has an empty label");
	if (looks_numeric(host) && !is_canonical_ipv4(host)) unsupported(label, "a numeric host must be a dotted-quad IPv4 address");
	return host;
}

}

std::string HttpUrl::origin() const {
	std::string out = scheme + "://" + host;
	if (port) out += ":" + std::to_string(*port);
	return out;
}

std::string HttpUrl::href() const { return origin() + path; }

std::size_t check_http_scheme(std::string_view value, std::string_view label) {
	//scheme ":" (RFC 3986)。無ければ相対 URL で、Node 版も "must be an absolute URL"
	std::size_t i = 0;
	if (value.empty() || !is_alpha(value[0])) not_absolute(label);
	while (i < value.size() && (is_alpha(value[i]) || is_digit(value[i]) || value[i] == '+' || value[i] == '-' || value[i] == '.')) ++i;
	if (i >= value.size() || value[i] != ':') not_absolute(label);
	const std::string scheme = lower(value.substr(0, i));
	if (scheme != "http" && scheme != "https") throw ConfigError(std::string(label) + " must use http or https");
	return i;
}

HttpUrl parse_http_url(std::string_view value, std::string_view label) {
	const std::size_t i = check_http_scheme(value, label);
	HttpUrl url;
	url.scheme = lower(value.substr(0, i));

	for (const char c : value) {
		const auto u = static_cast<unsigned char>(c);
		if (u <= 0x20 || u >= 0x7F) unsupported(label, "whitespace, control and non-ASCII characters are not accepted");
		if (c == '\\') unsupported(label, "a backslash is not accepted");
	}

	std::string_view rest = value.substr(i + 1);
	if (rest.substr(0, 2) != "//") unsupported(label, "\"//\" must follow the scheme");
	rest.remove_prefix(2);
	if (!rest.empty() && rest.front() == '/') unsupported(label, "extra slashes after \"//\" are not accepted");

	const std::size_t authority_end = rest.find_first_of("/?#");
	std::string_view authority = rest.substr(0, authority_end);
	rest = authority_end == std::string_view::npos ? std::string_view{} : rest.substr(authority_end);

	const std::size_t at = authority.rfind('@');
	if (at != std::string_view::npos) {
		url.userinfo = std::string(authority.substr(0, at));
		authority.remove_prefix(at + 1);
		//WHATWG は空の userinfo ("@" / ":@") を黙って消す。資格情報なしとも ありとも決めず、受けない
		if (url.userinfo.empty() || url.userinfo == ":") unsupported(label, "an empty userinfo is not accepted");
	}

	std::string_view host_part = authority;
	std::string_view port_part;
	bool has_port_separator = false;
	const std::size_t bracket = authority.find(']');
	const std::size_t colon = authority.find(':', bracket == std::string_view::npos ? 0 : bracket);
	if (colon != std::string_view::npos) {
		host_part = authority.substr(0, colon);
		port_part = authority.substr(colon + 1);
		has_port_separator = true;
	}
	url.host = parse_host(host_part, label);

	if (has_port_separator && !port_part.empty()) {
		long port = 0;
		for (const char c : port_part) {
			if (!is_digit(c)) not_absolute(label);
			port = port * 10 + (c - '0');
			if (port > 65535) not_absolute(label);
		}
		const int default_port = url.scheme == "https" ? 443 : 80;
		if (port != default_port) url.port = static_cast<int>(port);
	}

	const std::size_t path_end = rest.find_first_of("?#");
	const std::string_view path = rest.substr(0, path_end);
	if (path_end != std::string_view::npos) {
		const std::string_view tail = rest.substr(path_end);
		const std::size_t hash = tail.find('#');
		url.has_query = tail.front() == '?';
		url.has_fragment = hash != std::string_view::npos;
		//WHATWG は中身の無い "?" / "#" を search / hash が空として扱う (クエリ無しと同じに見える)。受けない
		const std::size_t query_length = url.has_query ? (hash == std::string_view::npos ? tail.size() : hash) - 1 : 0;
		const std::size_t fragment_length = url.has_fragment ? tail.size() - hash - 1 : 0;
		if ((url.has_query && query_length == 0) || (url.has_fragment && fragment_length == 0)) {
			unsupported(label, "an empty query or fragment is not accepted");
		}
	}

	url.path = path.empty() ? "/" : std::string(path);
	for (std::size_t k = 0; k < url.path.size(); ++k) {
		const char c = url.path[k];
		if (!is_path_char(c)) unsupported(label, "the path contains a character that needs percent-encoding");
		if (c == '%' && (k + 2 >= url.path.size() || !is_hex(url.path[k + 1]) || !is_hex(url.path[k + 2]))) {
			unsupported(label, "a '%' in the path must start a percent-encoded byte");
		}
	}
	std::size_t start = 1;
	while (start <= url.path.size()) {
		const std::size_t slash = url.path.find('/', start);
		const std::size_t end = slash == std::string::npos ? url.path.size() : slash;
		if (is_dot_segment(std::string_view(url.path).substr(start, end - start))) unsupported(label, "the path contains a dot segment");
		if (slash == std::string::npos) break;
		start = slash + 1;
	}
	return url;
}

}
