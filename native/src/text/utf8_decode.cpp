// Domain: native-foundation
//@spec 4.6 意図した差
#include "text/utf8_decode.hpp"

#include <cstdint>

namespace gn::text {
namespace {

void append_utf8(std::string& out, std::uint32_t cp) {
	if (cp < 0x80) {
		out.push_back(static_cast<char>(cp));
	} else if (cp < 0x800) {
		out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else if (cp < 0x10000) {
		out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else {
		out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	}
}

constexpr std::uint32_t REPLACEMENT = 0xFFFD;

}

std::string decode_utf8_lossy(std::string_view bytes) {
	std::string out;
	out.reserve(bytes.size());
	std::uint32_t cp = 0;
	int needed = 0;
	int seen = 0;
	unsigned lower = 0x80;
	unsigned upper = 0xBF;
	std::size_t i = 0;
	while (i < bytes.size()) {
		const auto b = static_cast<unsigned char>(bytes[i]);
		if (needed == 0) {
			++i;
			if (b <= 0x7F) {
				out.push_back(static_cast<char>(b));
			} else if (b >= 0xC2 && b <= 0xDF) {
				needed = 1;
				cp = b & 0x1Fu;
			} else if (b >= 0xE0 && b <= 0xEF) {
				if (b == 0xE0) lower = 0xA0;
				if (b == 0xED) upper = 0x9F;
				needed = 2;
				cp = b & 0x0Fu;
			} else if (b >= 0xF0 && b <= 0xF4) {
				if (b == 0xF0) lower = 0x90;
				if (b == 0xF4) upper = 0x8F;
				needed = 3;
				cp = b & 0x07u;
			} else {
				append_utf8(out, REPLACEMENT);
			}
			continue;
		}
		if (b < lower || b > upper) {
			//途中で切れた列は U+FFFD 1 つにし、このバイトは読み直す (WHATWG の "prepend")
			cp = 0;
			needed = 0;
			seen = 0;
			lower = 0x80;
			upper = 0xBF;
			append_utf8(out, REPLACEMENT);
			continue;
		}
		++i;
		lower = 0x80;
		upper = 0xBF;
		cp = (cp << 6) | (b & 0x3Fu);
		if (++seen == needed) {
			append_utf8(out, cp);
			cp = 0;
			needed = 0;
			seen = 0;
		}
	}
	if (needed != 0) append_utf8(out, REPLACEMENT);
	return out;
}

bool is_valid_utf8(std::string_view bytes) { return decode_utf8_lossy(bytes) == bytes; }

}
