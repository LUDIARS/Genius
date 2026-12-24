// Domain: native-foundation
#pragma once
//JavaScript の文字列操作を UTF-8 の std::string で同じ結果になるように行う
//  zod の .trim() は String.prototype.trim (Unicode の空白 U+3000 なども落とす)、.max(n) は UTF-16 の符号単位で
//  数える。カード本文は日本語なので ASCII の空白・バイト長で代用すると Node 版と結果が変わる
//  不正な UTF-8 のバイトは 1 バイトを 1 文字 (U+FFFD 相当、UTF-16 で 1 単位) として扱う
#include <cstddef>
#include <string>
#include <string_view>

namespace gn::text {

//String.prototype.trim / trimStart / trimEnd (WhiteSpace と LineTerminator を落とす)
std::string js_trim(std::string_view s);
std::string js_trim_start(std::string_view s);
std::string js_trim_end(std::string_view s);

//String.prototype.length (UTF-16 の符号単位の数。BMP 外の文字は 2)
std::size_t utf16_length(std::string_view s);
//String.prototype.slice(0, units) を UTF-8 に戻したもの。BMP 外の文字の途中で切れると JS では片割れの
//サロゲートが残り、Node はそれを UTF-8 にするとき U+FFFD にするので、ここでも U+FFFD を置く
std::string js_slice_utf16(std::string_view s, std::size_t units);
//正規表現の /\s+/g を " " に置き換えたもの (text.replace(/\s+/g, " "))
std::string js_collapse_spaces(std::string_view s);

//JSON.stringify(<string>) と同じ綴り (" \ と制御文字だけを escape、\b \f \n \r \t は短い形、
//ほかの制御文字は \u00xx (小文字)、0x7F と非 ASCII はそのまま)
std::string json_stringify_string(std::string_view s);

}
