#include "text/js_uri.hpp"

namespace gn::text {
namespace {

bool is_unreserved(unsigned char c) {
	if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return true;
	switch (c) {
	case '-': case '_': case '.': case '!': case '~': case '*': case '\'': case '(': case ')':
		return true;
	default:
		return false;
	}
}

}

std::string js_encode_uri_component(std::string_view value) {
	static constexpr char HEX[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(value.size());
	for (const char ch : value) {
		const auto c = static_cast<unsigned char>(ch);
		if (is_unreserved(c)) {
			out.push_back(ch);
		} else {
			out.push_back('%');
			out.push_back(HEX[c >> 4]);
			out.push_back(HEX[c & 0x0F]);
		}
	}
	return out;
}

}
