// Domain: configuration
#include "config/allowed_origin.hpp"

#include <string>

#include "config/errors.hpp"
#include "config/http_url.hpp"

namespace gn::config {
namespace {

//Node 版の /^https?:\/\/[^\s/?#\\]+\/?$/i。分解した結果だけでなく入力の綴りも見る
//(WHATWG は "/%2e" を "/" に解決するので、分解後のパスだけを見ると素通りする)
bool has_origin_syntax(std::string_view value) {
	const std::size_t sep = value.find("://");
	if (sep == std::string_view::npos) return false;
	std::string_view rest = value.substr(sep + 3);
	if (!rest.empty() && rest.back() == '/') rest.remove_suffix(1);
	if (rest.empty()) return false;
	for (const char c : rest) {
		if (c == '/' || c == '?' || c == '#' || c == '\\' || c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') return false;
	}
	return true;
}

//"//" の後ろ、最初の "/?#\" までに "@" があるか (資格情報の有無)
bool has_userinfo(std::string_view value, std::size_t scheme_length) {
	std::string_view rest = value.substr(scheme_length + 1);
	if (rest.substr(0, 2) == "//") rest.remove_prefix(2);
	const std::string_view authority = rest.substr(0, rest.find_first_of("/?#\\"));
	const std::size_t at = authority.rfind('@');
	if (at == std::string_view::npos) return false;
	//"@" / ":@" は WHATWG では資格情報なしになる。ここでは資格情報と呼ばず、続く分解が「普通の形でない」で断る
	const std::string_view userinfo = authority.substr(0, at);
	return !(userinfo.empty() || userinfo == ":");
}

}

std::string normalize_allowed_origin(std::string_view value, std::string_view label) {
	const std::string name(label);
	//判定の順は Node 版と同じ: スキーム → 資格情報 → 綴り (パス等) → 分解
	const std::size_t scheme_length = check_http_scheme(value, label);
	if (has_userinfo(value, scheme_length)) throw ConfigError(name + " must not contain credentials");
	if (!has_origin_syntax(value)) throw ConfigError(name + " must not contain a path, query, or fragment");
	return parse_http_url(value, label).origin();
}

}
