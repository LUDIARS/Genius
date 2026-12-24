// Domain: native-foundation
#include "text/code_points.hpp"

namespace gn::text {
namespace {

//UTF-16 で並べるときの最初の符号単位 (BMP 外は上位サロゲート)。同じなら次の単位で比べる
std::uint32_t first_unit(std::uint32_t cp) { return cp < 0x10000 ? cp : 0xD800 + ((cp - 0x10000) >> 10); }
std::uint32_t second_unit(std::uint32_t cp) { return cp < 0x10000 ? 0 : 0xDC00 + ((cp - 0x10000) & 0x3FF); }

}

CodePoint next_code_point(std::string_view s, std::size_t i) {
	const auto b0 = static_cast<unsigned char>(s[i]);
	if (b0 < 0x80) return { b0, 1 };
	std::size_t need = 0;
	std::uint32_t cp = 0;
	std::uint32_t min = 0;
	if ((b0 & 0xE0) == 0xC0) { need = 1; cp = b0 & 0x1Fu; min = 0x80; }
	else if ((b0 & 0xF0) == 0xE0) { need = 2; cp = b0 & 0x0Fu; min = 0x800; }
	else if ((b0 & 0xF8) == 0xF0) { need = 3; cp = b0 & 0x07u; min = 0x10000; }
	else return { 0xFFFD, 1 };
	if (i + need >= s.size()) return { 0xFFFD, 1 };	//続きのバイトが足りない
	for (std::size_t k = 1; k <= need; ++k) {
		const auto b = static_cast<unsigned char>(s[i + k]);
		if ((b & 0xC0) != 0x80) return { 0xFFFD, 1 };
		cp = (cp << 6) | (b & 0x3Fu);
	}
	if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return { 0xFFFD, 1 };
	return { cp, need + 1 };
}

bool is_js_space(std::uint32_t cp) {
	switch (cp) {
	case 0x09: case 0x0A: case 0x0B: case 0x0C: case 0x0D: case 0x20: case 0xA0: case 0x1680:
	case 0x2028: case 0x2029: case 0x202F: case 0x205F: case 0x3000: case 0xFEFF:
		return true;
	default:
		return cp >= 0x2000 && cp <= 0x200A;
	}
}

bool is_js_line_terminator(std::uint32_t cp) { return cp == 0x0A || cp == 0x0D || cp == 0x2028 || cp == 0x2029; }

int js_compare(std::string_view left, std::string_view right) {
	std::size_t i = 0;
	std::size_t j = 0;
	while (i < left.size() && j < right.size()) {
		const auto a = next_code_point(left, i);
		const auto b = next_code_point(right, j);
		if (a.value != b.value) {
			if (first_unit(a.value) != first_unit(b.value)) return first_unit(a.value) < first_unit(b.value) ? -1 : 1;
			return second_unit(a.value) < second_unit(b.value) ? -1 : 1;
		}
		i += a.length;
		j += b.length;
	}
	if (i < left.size()) return 1;
	if (j < right.size()) return -1;
	return 0;
}

}
