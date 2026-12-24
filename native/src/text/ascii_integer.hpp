// Domain: native-foundation
#pragma once
//文字列から整数への変換 (RULE_CODE_CPP §C2.2)。JS の数の読み方が要る所は js_number.hpp を使う
#include <charconv>
#include <concepts>
#include <optional>
#include <string_view>
#include <system_error>

namespace gn::text {

//文字列の全部が 1 つの整数のときだけ値を返す。空・余りの文字 (前後の空白、"+"、"0x")・T に収まらない値は nullopt
template <std::integral T>
[[nodiscard]] std::optional<T> parse_ascii_integer(std::string_view text, int base = 10) {
	T value{};
	const char* const end = text.data() + text.size();
	const auto result = std::from_chars(text.data(), end, value, base);
	if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
	return value;
}

}
