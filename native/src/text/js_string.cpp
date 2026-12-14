#include "text/js_string.hpp"

#include <cstdint>
#include <cstdio>

namespace gn::text {
namespace {

//s[i] から 1 文字読む。戻り値は符号点 (不正なら 0xFFFD)、length にバイト数
std::uint32_t decode(std::string_view s, std::size_t i, std::size_t& length) {
	const auto b0 = static_cast<unsigned char>(s[i]);
	length = 1;
	if (b0 < 0x80) return b0;
	std::size_t need = 0;
	std::uint32_t cp = 0;
	std::uint32_t min = 0;
	if ((b0 & 0xE0) == 0xC0) { need = 1; cp = b0 & 0x1Fu; min = 0x80; }
	else if ((b0 & 0xF0) == 0xE0) { need = 2; cp = b0 & 0x0Fu; min = 0x800; }
	else if ((b0 & 0xF8) == 0xF0) { need = 3; cp = b0 & 0x07u; min = 0x10000; }
	else return 0xFFFD;
	if (i + need >= s.size()) return 0xFFFD;	//続きのバイトが足りない
	for (std::size_t k = 1; k <= need; ++k) {
		const auto b = static_cast<unsigned char>(s[i + k]);
		if ((b & 0xC0) != 0x80) return 0xFFFD;
		cp = (cp << 6) | (b & 0x3Fu);
	}
	if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return 0xFFFD;
	length = need + 1;
	return cp;
}

//ECMAScript の WhiteSpace + LineTerminator
bool is_js_space(std::uint32_t cp) {
	switch (cp) {
	case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x20: case 0xA0: case 0x1680:
	case 0x2028: case 0x2029: case 0x202F: case 0x205F: case 0x3000: case 0xFEFF:
		return true;
	default:
		return cp >= 0x2000 && cp <= 0x200A;
	}
}

std::size_t first_non_space(std::string_view s) {
	std::size_t i = 0;
	while (i < s.size()) {
		std::size_t length = 0;
		if (!is_js_space(decode(s, i, length))) break;
		i += length;
	}
	return i;
}

std::size_t end_of_non_space(std::string_view s) {
	std::size_t end = 0;
	std::size_t i = 0;
	while (i < s.size()) {
		std::size_t length = 0;
		const bool space = is_js_space(decode(s, i, length));
		i += length;
		if (!space) end = i;
	}
	return end;
}

}

std::string js_trim_start(std::string_view s) { return std::string(s.substr(first_non_space(s))); }

std::string js_trim_end(std::string_view s) { return std::string(s.substr(0, end_of_non_space(s))); }

std::string js_trim(std::string_view s) {
	const std::size_t end = end_of_non_space(s);
	const std::size_t start = first_non_space(s.substr(0, end));
	return std::string(s.substr(start, end - start));
}

std::size_t utf16_length(std::string_view s) {
	std::size_t units = 0;
	std::size_t i = 0;
	while (i < s.size()) {
		std::size_t length = 0;
		units += decode(s, i, length) >= 0x10000 ? std::size_t{ 2 } : std::size_t{ 1 };
		i += length;
	}
	return units;
}

std::string json_stringify_string(std::string_view s) {
	std::string out;
	out.reserve(s.size() + 2);
	out.push_back('"');
	for (const char ch : s) {
		const auto c = static_cast<unsigned char>(ch);
		switch (c) {
		case '"': out += "\\\""; break;
		case '\\': out += "\\\\"; break;
		case '\b': out += "\\b"; break;
		case '\f': out += "\\f"; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			if (c < 0x20) {
				char buf[8];
				std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
				out += buf;
			} else {
				out.push_back(ch);
			}
		}
	}
	out.push_back('"');
	return out;
}

}
