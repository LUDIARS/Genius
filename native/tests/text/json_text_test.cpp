// Domain: native-foundation
//json::parse の上限と、key の多いオブジェクトの作り方。Node 版との突き合わせは gn.text.js_compat が行う
#include <string>

#include "check.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "json/v8_parse_error.hpp"

using namespace gn::json;

namespace {

std::string nested(std::size_t depth) { return std::string(depth, '[') + std::string(depth, ']'); }

}

GN_TEST("refuses JSON that nests deeper than the limit instead of running out of stack") {
	//一番外側の値が 0 段目
	const Value deepest = parse(nested(MAX_PARSE_DEPTH + 1));
	GN_CHECK_EQ(stringify(deepest), nested(MAX_PARSE_DEPTH + 1));
	GN_CHECK(Value(deepest) == deepest);
	GN_CHECK_THROWS_WITH(parse(nested(MAX_PARSE_DEPTH + 2)), ParseError, "nests too deeply");
	for (const char* open : { "[", "{\"a\":" }) {
		std::string text;
		for (int i = 0; i < 100'000; ++i) text += open;
		GN_CHECK_THROWS_WITH(parse(text), ParseError, "nests too deeply");
		GN_CHECK(!v8_json_error_position(text));
	}
}

GN_TEST("builds an object the same as setting its keys in order") {
	for (const std::size_t count : { std::size_t{ 5 }, std::size_t{ 100 } }) {
		Value::Object entries;
		Value expected = Value::object();
		for (std::size_t i = 0; i < count; ++i) {
			//index の key (降順)・名前の key・同じ key が混ざる
			std::string key = i % 3 == 0 ? std::to_string(1000 - i) : "k" + std::to_string(i % 40);
			const Value value(static_cast<double>(i));
			entries.push_back(Member{ key, value });
			expected.set(std::move(key), value);
		}
		GN_CHECK_EQ(stringify(Value::object_from(std::move(entries))), stringify(expected));
	}
}

GN_TEST_MAIN()
