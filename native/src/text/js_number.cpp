// Domain: native-foundation
#include "text/js_number.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>

#include "text/js_string.hpp"

namespace gn::text {
namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool is_hex_digit(char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

//from_chars が範囲外を返したときの値 (JS は Infinity か 0 に丸める)。仮数の先頭の桁の位置と指数で向きを決める
double out_of_range_value(std::string_view digits) {
	long long point = -1;
	long long first_nonzero = -1;
	long long position = 0;
	std::size_t i = 0;
	for (; i < digits.size() && digits[i] != 'e' && digits[i] != 'E'; ++i) {
		if (digits[i] == '.') {
			point = position;
			continue;
		}
		if (first_nonzero < 0 && digits[i] != '0') first_nonzero = position;
		++position;
	}
	if (first_nonzero < 0) return 0.0;
	if (point < 0) point = position;
	//書かれた桁の数より十分大きな指数は、向きだけが効くので頭打ちにする (long long に入らない指数と、下の足し算の桁あふれを防ぐ)
	constexpr long long MAX_EXPONENT = 1'000'000'000'000'000;
	long long exponent = 0;
	if (i < digits.size()) {
		const bool negative = digits[i + 1] == '-';
		const char* first = digits.data() + i + 1 + (negative || digits[i + 1] == '+' ? 1 : 0);
		if (std::from_chars(first, digits.data() + digits.size(), exponent).ec == std::errc::result_out_of_range) exponent = MAX_EXPONENT;
		exponent = std::min(exponent, MAX_EXPONENT) * (negative ? -1 : 1);
	}
	//値の桁の位置 (10^magnitude の桁から始まる)
	const long long magnitude = point - first_nonzero - 1 + exponent;
	return magnitude > 0 ? std::numeric_limits<double>::infinity() : 0.0;
}

double parse_decimal(std::string_view body) {
	double value = 0;
	const auto result = std::from_chars(body.data(), body.data() + body.size(), value, std::chars_format::general);
	if (result.ec == std::errc::result_out_of_range) return out_of_range_value(body);
	if (result.ec != std::errc() || result.ptr != body.data() + body.size()) return std::numeric_limits<double>::quiet_NaN();
	return value;
}

//StrUnsignedDecimalLiteral: digits [. digits] [exp] | . digits [exp] (桁は ASCII だけ)
bool is_unsigned_decimal(std::string_view s) {
	std::size_t i = 0;
	std::size_t int_digits = 0;
	while (i < s.size() && is_digit(s[i])) { ++i; ++int_digits; }
	std::size_t frac_digits = 0;
	if (i < s.size() && s[i] == '.') {
		++i;
		while (i < s.size() && is_digit(s[i])) { ++i; ++frac_digits; }
	}
	if (int_digits == 0 && frac_digits == 0) return false;
	if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
		++i;
		if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
		std::size_t exp_digits = 0;
		while (i < s.size() && is_digit(s[i])) { ++i; ++exp_digits; }
		if (exp_digits == 0) return false;
	}
	return i == s.size();
}

//2 進・8 進の桁を 16 進に直してから from_chars の hex で読む (大きな値も正しく丸める)
double parse_radix(std::string_view digits, int bits_per_digit) {
	std::string bits;
	for (const char c : digits) {
		const int v = c - '0';
		for (int b = bits_per_digit - 1; b >= 0; --b) bits.push_back(((v >> b) & 1) != 0 ? '1' : '0');
	}
	while (bits.size() % 4 != 0) bits.insert(bits.begin(), '0');
	std::string hex;
	for (std::size_t i = 0; i < bits.size(); i += 4) {
		int v = 0;
		for (std::size_t k = 0; k < 4; ++k) v = v * 2 + (bits[i + k] - '0');
		hex.push_back("0123456789abcdef"[v]);
	}
	double value = 0;
	const auto result = std::from_chars(hex.data(), hex.data() + hex.size(), value, std::chars_format::hex);
	if (result.ec == std::errc::result_out_of_range) return std::numeric_limits<double>::infinity();
	return value;
}

}

std::string js_number_to_string(double value) {
	if (std::isnan(value)) return "NaN";
	if (std::isinf(value)) return value > 0 ? "Infinity" : "-Infinity";
	if (value == 0) return "0";	//-0 も "0"
	std::string sign;
	if (value < 0) {
		sign = "-";
		value = -value;
	}
	//最短で元に戻る桁 (d.ddde±x)。JS の Number::toString も同じ最短の桁を選ぶ
	char buffer[64];
	const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::scientific);
	const std::string_view text(buffer, static_cast<std::size_t>(result.ptr - buffer));
	const auto e = text.find('e');
	std::string digits;
	for (const char c : text.substr(0, e)) {
		if (c != '.') digits.push_back(c);
	}
	int exponent = 0;
	const auto exponent_text = text.substr(e + 1);
	std::from_chars(exponent_text.data() + (exponent_text.front() == '+' ? 1 : 0), exponent_text.data() + exponent_text.size(), exponent);
	const int k = static_cast<int>(digits.size());
	const int n = exponent + 1;	//小数点の位置 (ECMA-262 Number::toString の n)
	if (k <= n && n <= 21) return sign + digits + std::string(static_cast<std::size_t>(n - k), '0');
	if (0 < n && n <= 21) return sign + digits.substr(0, static_cast<std::size_t>(n)) + "." + digits.substr(static_cast<std::size_t>(n));
	if (-6 < n && n <= 0) return sign + "0." + std::string(static_cast<std::size_t>(-n), '0') + digits;
	const int shown = n - 1;
	const std::string exponent_part = std::string("e") + (shown < 0 ? "-" : "+") + std::to_string(shown < 0 ? -shown : shown);
	if (k == 1) return sign + digits + exponent_part;
	return sign + digits.substr(0, 1) + "." + digits.substr(1) + exponent_part;
}

double js_string_to_number(std::string_view text) {
	const std::string trimmed = js_trim(text);
	const std::string_view s = trimmed;
	if (s.empty()) return 0.0;
	constexpr double nan = std::numeric_limits<double>::quiet_NaN();
	if (s.size() > 2 && s[0] == '0') {
		const char prefix = s[1];
		const std::string_view digits = s.substr(2);
		auto all = [&](auto predicate) {
			for (const char c : digits) {
				if (!predicate(c)) return false;
			}
			return true;
		};
		if (prefix == 'x' || prefix == 'X') {
			if (!all(is_hex_digit)) return nan;
			double value = 0;
			const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), value, std::chars_format::hex);
			if (result.ec == std::errc::result_out_of_range) return std::numeric_limits<double>::infinity();
			return value;
		}
		if (prefix == 'o' || prefix == 'O') return all([](char c) { return c >= '0' && c <= '7'; }) ? parse_radix(digits, 3) : nan;
		if (prefix == 'b' || prefix == 'B') return all([](char c) { return c == '0' || c == '1'; }) ? parse_radix(digits, 1) : nan;
	}
	std::string_view body = s;
	bool negative = false;
	if (body.front() == '+' || body.front() == '-') {
		negative = body.front() == '-';
		body.remove_prefix(1);
	}
	if (body == "Infinity") return negative ? -std::numeric_limits<double>::infinity() : std::numeric_limits<double>::infinity();
	if (!is_unsigned_decimal(body)) return nan;
	const double value = parse_decimal(body);
	return negative ? -value : value;
}

}
