// Domain: native-foundation
//@spec SPEC-GENIUS-NATIVE-FUZZ
//JSON.parse (要求と応答の本文・transcript の行・LLM の出力・DB の列)
#include "fuzz_support.hpp"
#include "json/stringify.hpp"
#include "json/v8_parse_error.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string text = fuzz::text_of(data, size);
	const auto error_position = json::v8_json_error_position(text);
	const auto value = fuzz::json_of(text);
	if (!value) return 0;
	fuzz::require(!error_position, "a text that is read has no error position");
	const std::string written = json::stringify(*value);
	const auto again = fuzz::json_of(written);
	fuzz::require(again && json::stringify(*again) == written, "a written value reads back the same");
	const auto indented = fuzz::json_of(json::stringify(*value, 2));
	fuzz::require(indented && json::stringify(*indented) == written, "an indented value reads back the same");
	return 0;
}
