// Domain: native-foundation
#include "text/js_string.hpp"

#include <cstdint>
#include <cstdio>

#include "text/code_points.hpp"

namespace gn::text {
namespace {

std::uint32_t decode(std::string_view s, std::size_t i, std::size_t& length) {
	const auto cp = next_code_point(s, i);
	length = cp.length;
	return cp.value;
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

std::string js_slice_utf16(std::string_view s, std::size_t units) {
	std::string out;
	std::size_t taken = 0;
	std::size_t i = 0;
	while (i < s.size() && taken < units) {
		std::size_t length = 0;
		const bool astral = decode(s, i, length) >= 0x10000;
		if (astral && taken + 2 > units) {
			out += "\xEF\xBF\xBD";
			return out;
		}
		out.append(s.substr(i, length));
		taken += astral ? 2 : 1;
		i += length;
	}
	return out;
}

std::string js_collapse_spaces(std::string_view s) {
	std::string out;
	bool in_space = false;
	std::size_t i = 0;
	while (i < s.size()) {
		const CodePoint cp = next_code_point(s, i);
		if (is_js_space(cp.value)) {
			if (!in_space) out += ' ';
			in_space = true;
		} else {
			out.append(s.substr(i, cp.length));
			in_space = false;
		}
		i += cp.length;
	}
	return out;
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
