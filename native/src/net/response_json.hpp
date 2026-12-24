// Domain: native-foundation
#pragma once
//応答の本文を Response#json() と同じに読む: UTF-8 として復号し (不正なバイトは U+FFFD)、先頭の BOM を落として JSON.parse
#include <string_view>

#include "json/value.hpp"

namespace gn::net {

//読めなければ json::ParseError (空の本文も ParseError。Response#json と同じ)
json::Value parse_response_json(std::string_view body);

}
