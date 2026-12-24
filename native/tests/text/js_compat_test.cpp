// Domain: native-foundation
//JS の数値・JSON の扱いを Node 版と突き合わせる。期待値は native/tests/tools/js-compat.ts が Node で計算する
//(ctest の fixture が GN_JS_COMPAT_JSON にパスを渡す)
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include "../check.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "json/v8_parse_error.hpp"
#include "text/ascii_integer.hpp"
#include "text/js_date.hpp"
#include "text/js_number.hpp"

namespace {

gn::json::Value expectations() {
	const char* path = std::getenv("GN_JS_COMPAT_JSON");
	if (path == nullptr || *path == '\0') throw gn::test::Failure("GN_JS_COMPAT_JSON is not set (run this through ctest)");
	std::ifstream file(path, std::ios::binary);
	std::ostringstream text;
	text << file.rdbuf();
	return gn::json::parse(text.str());
}

std::string show(double value) { return value == 0 && std::signbit(value) ? "-0" : gn::text::js_number_to_string(value); }

}

GN_TEST("converts strings to numbers exactly as Number(string)") {
	const auto data = expectations();
	std::size_t checked = 0;
	for (const auto& item : data.find("numbers")->as_array()) {
		const auto& input = item.find("input")->as_string();
		const auto& expected = item.find("output")->as_string();
		const auto actual = show(gn::text::js_string_to_number(input));
		if (actual != expected) throw gn::test::Failure("Number(\"" + input + "\"): C++ " + actual + ", Node " + expected);
		++checked;
	}
	GN_CHECK(checked > 50);
}

GN_TEST("formats doubles exactly as String(number)") {
	const auto data = expectations();
	std::size_t checked = 0;
	for (const auto& item : data.find("doubles")->as_array()) {
		const auto bits = gn::text::parse_ascii_integer<std::uint64_t>(item.find("bits")->as_string(), 16).value();
		const double value = std::bit_cast<double>(bits);
		const auto& expected = item.find("text")->as_string();
		const auto actual = show(value);
		if (actual != expected) throw gn::test::Failure("String(0x" + item.find("bits")->as_string() + "): C++ " + actual + ", Node " + expected);
		++checked;
	}
	GN_CHECK(checked > 20000);
}

GN_TEST("parses and stringifies JSON exactly as JSON.parse and JSON.stringify") {
	const auto data = expectations();
	for (const auto& item : data.find("json")->as_array()) {
		const auto& input = item.find("input")->as_string();
		const bool node_rejects = item.find("error") != nullptr;
		gn::json::Value value;
		try {
			value = gn::json::parse(input);
		} catch (const gn::json::ParseError&) {
			if (!node_rejects) throw gn::test::Failure("C++ rejected JSON that Node parses: " + input);
			continue;
		}
		if (node_rejects) throw gn::test::Failure("C++ parsed JSON that Node rejects: " + input);
		const auto compact = gn::json::stringify(value);
		const auto pretty = gn::json::stringify(value, 2);
		if (compact != item.find("compact")->as_string()) {
			throw gn::test::Failure("JSON.stringify(" + input + "): C++ " + compact + ", Node " + item.find("compact")->as_string());
		}
		if (pretty != item.find("pretty")->as_string()) {
			throw gn::test::Failure("JSON.stringify(" + input + ", null, 2): C++\n" + pretty + "\nNode\n" + item.find("pretty")->as_string());
		}
	}
}

GN_TEST("parses dates exactly as Date.parse in this time zone") {
	const auto data = expectations();
	for (const auto& item : data.find("dates")->as_array()) {
		const auto& input = item.find("input")->as_string();
		const auto* output = item.find("output");
		const auto actual = gn::text::js_date_parse(input);
		const std::string shown = actual ? gn::text::js_number_to_string(*actual) : "NaN";
		const std::string expected = output->is_null() ? "NaN" : gn::text::js_number_to_string(output->as_number());
		if (shown != expected) throw gn::test::Failure("Date.parse(\"" + input + "\"): C++ " + shown + ", Node " + expected);
	}
}

GN_TEST("reads the local year and month exactly as Date#getFullYear and getMonth") {
	const auto data = expectations();
	for (const auto& item : data.find("months")->as_array()) {
		const double ms = item.find("ms")->as_number();
		const auto local = gn::text::local_year_month(ms);
		GN_CHECK_EQ(static_cast<double>(local.year), item.find("year")->as_number());
		GN_CHECK_EQ(static_cast<double>(local.month), item.find("month")->as_number());
	}
}

GN_TEST("finds the SyntaxError position exactly as V8 reports it") {
	const auto data = expectations();
	std::size_t count = 0;
	for (const auto& item : data.find("jsonErrors")->as_array()) {
		const auto& input = item.find("input")->as_string();
		const auto* expected = item.find("position");
		const auto actual = gn::json::v8_json_error_position(input);
		const std::string actual_text = actual ? std::to_string(*actual) : "none";
		const std::string expected_text = expected->is_null() ? "none" : gn::text::js_number_to_string(expected->as_number());
		if (actual_text != expected_text) {
			throw gn::test::Failure("JSON.parse(" + gn::json::stringify(gn::json::Value(input)) + "): C++ " + actual_text + ", Node " + expected_text);
		}
		++count;
	}
	GN_CHECK(count > 500);
}

GN_TEST_MAIN()
