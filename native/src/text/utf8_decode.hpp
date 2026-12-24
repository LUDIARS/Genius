// Domain: native-foundation
#pragma once
//バイト列を Node の Buffer.toString("utf8") / readFile(path, "utf8") と同じ文字列にする
//  不正なバイト列は WHATWG Encoding の UTF-8 decoder どおり「最大の部分列ごとに U+FFFD 1 つ」に置き換える
//  (V8 の decoder と同じ)。BOM は落とさない (Node も落とさない)。戻り値は常に正しい UTF-8
#include <string>
#include <string_view>

namespace gn::text {

std::string decode_utf8_lossy(std::string_view bytes);

//bytes がそのままで正しい UTF-8 か (decode_utf8_lossy(bytes) == bytes と同じ)
bool is_valid_utf8(std::string_view bytes);

}
