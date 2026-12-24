// Domain: native-foundation
#pragma once
//UTF-8 の std::string を符号点で読む道具と、ECMAScript の文字の分類
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace gn::text {

struct CodePoint {
	std::uint32_t value = 0;
	std::size_t length = 1;	//バイト数
};

//s[i] から 1 文字読む。不正なバイトは 1 バイトを U+FFFD 1 文字として返す
CodePoint next_code_point(std::string_view s, std::size_t i);

//ECMAScript の WhiteSpace + LineTerminator (正規表現の \s と String.prototype.trim が落とす文字)
bool is_js_space(std::uint32_t cp);

//ECMAScript の LineTerminator (正規表現の . が一致しない文字)
bool is_js_line_terminator(std::uint32_t cp);

//文字列の < (UTF-16 の符号単位の順)。BMP の U+E000〜U+FFFF は BMP 外の文字より後に並ぶ (UTF-8 のバイト順と違う)
int js_compare(std::string_view left, std::string_view right);

}
