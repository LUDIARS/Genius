// Domain: native-foundation
//@spec SPEC-GENIUS-NATIVE-FUZZ
//UTF-8 の復号と、JS の数・日時・文字列の読み方 (ファイル・応答・クエリの値)
#include <cmath>
#include <cstdint>

#include "fuzz_support.hpp"
#include "text/code_points.hpp"
#include "text/js_date.hpp"
#include "text/js_number.hpp"
#include "text/js_string.hpp"
#include "text/js_uri.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string text = fuzz::text_of(data, size);
	fuzz::require(text::is_valid_utf8(text), "decoded text is valid UTF-8");

	const double number = text::js_string_to_number(text);
	const double again = text::js_string_to_number(text::js_number_to_string(number));
	fuzz::require(number == again || (std::isnan(number) && std::isnan(again)), "a number reads back the same");

	if (const auto parsed = text::js_date_parse(text)) {
		fuzz::require(std::isfinite(*parsed) && std::fabs(*parsed) <= 8.64e15, "a date is within the range of Date");
		const auto local = text::local_year_month(*parsed);
		fuzz::require(local.month >= 1 && local.month <= 12, "a month is 1 to 12");
		static_cast<void>(text::iso_date_of_day(text::local_day_number(*parsed)));
	}

	for (const std::string& encoded : { text::js_encode_uri_component(text), text::js_encode_form_component(text) }) {
		for (const char c : encoded) fuzz::require(c > 0x20 && c < 0x7F, "an encoded value is printable ASCII");
	}
	const std::string trimmed = text::js_trim(text);
	fuzz::require(text::js_trim(trimmed) == trimmed, "trim is stable");
	const std::size_t length = text::utf16_length(text);
	const std::string half = text::js_slice_utf16(text, length / 2);
	fuzz::require(text::utf16_length(half) <= length, "a slice is not longer");
	fuzz::require(text::is_valid_utf8(half), "a slice is valid UTF-8");
	fuzz::require(text::js_compare(text, text) == 0, "a text equals itself");
	fuzz::require(text::js_compare(text, half) == -text::js_compare(half, text), "the order has no direction");
	return 0;
}
