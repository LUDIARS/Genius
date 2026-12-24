// Domain: native-foundation
#include "net/response_json.hpp"

#include <string>

#include "json/parse.hpp"
#include "text/utf8_decode.hpp"

namespace gn::net {

json::Value parse_response_json(std::string_view body) {
	std::string text = text::decode_utf8_lossy(body);
	if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);
	return json::parse(text);
}

}
