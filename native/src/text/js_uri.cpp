// Domain: native-foundation
//@spec 4.6 意図した差
#include "text/js_uri.hpp"

#include <algorithm>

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

//keep(c) でないバイトを %XX にする
template <class Keep>
std::string percent_encode(std::string_view value, Keep keep) {
	static constexpr char HEX[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(value.size());
	for (const char ch : value) {
		const auto c = static_cast<unsigned char>(ch);
		if (keep(c)) {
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

std::string js_encode_uri_component(std::string_view value) { return percent_encode(value, is_unreserved); }

std::string js_encode_form_component(std::string_view value) {
	std::string out = percent_encode(value, [](unsigned char c) {
		return c == ' ' || c == '*' || (is_unreserved(c) && c != '!' && c != '~' && c != '\'' && c != '(' && c != ')');
	});
	std::ranges::replace(out, ' ', '+');
	return out;
}

}
