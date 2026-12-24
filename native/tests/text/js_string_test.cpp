// Domain: native-foundation
//text/js_string のテスト (JS の String.prototype.trim / length / JSON.stringify と同じ結果になること)
//Node 版との突き合わせは gn.text.node_compat が行う
#include <string>

#include "check.hpp"
#include "text/js_string.hpp"

using namespace gn::text;

GN_TEST("trims ECMAScript whitespace including ideographic space, NBSP and BOM") {
	GN_CHECK_EQ(js_trim("\t\n\v\f\r         　﻿x y　"), std::string("x y"));
	GN_CHECK_EQ(js_trim_start("　 a "), std::string("a "));
	GN_CHECK_EQ(js_trim_end(" a 　"), std::string(" a"));
	//U+200B (ゼロ幅スペース) と U+0085 (NEL) は JS の trim で落ちない
	GN_CHECK_EQ(js_trim("​x\u0085"), std::string("​x\u0085"));
	GN_CHECK_EQ(js_trim("　　"), std::string());
}

GN_TEST("counts UTF-16 code units, with invalid bytes as one unit each") {
	GN_CHECK_EQ(utf16_length("abc"), std::size_t{ 3 });
	GN_CHECK_EQ(utf16_length("設計"), std::size_t{ 2 });
	GN_CHECK_EQ(utf16_length("😀"), std::size_t{ 2 });
	GN_CHECK_EQ(utf16_length(std::string("\xff\xfe", 2)), std::size_t{ 2 });
	GN_CHECK_EQ(utf16_length(std::string("\xe3\x81", 2)), std::size_t{ 2 });	//途中で切れた 3 バイト文字
}

GN_TEST("spells strings like JSON.stringify") {
	GN_CHECK_EQ(json_stringify_string(std::string("a\"b\\c\b\f\n\r\t\x01\x1f\x7f設", 16)), std::string("\"a\\\"b\\\\c\\b\\f\\n\\r\\t\\u0001\\u001f\x7f設\""));
}

GN_TEST_MAIN()
