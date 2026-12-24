// Domain: http-api
#include "api/input_reader.hpp"

#include <algorithm>
#include <cmath>

#include "text/js_number.hpp"
#include "text/js_string.hpp"

namespace gn::api {
namespace {

constexpr double MAX_SAFE_INTEGER = 9007199254740991.0;

//zod の parsedType
std::string type_of(const json::Value* value) {
	if (value == nullptr) return "undefined";
	if (value->is_null()) return "null";
	if (value->is_bool()) return "boolean";
	if (value->is_number()) return std::isnan(value->as_number()) ? "NaN" : "number";
	if (value->is_string()) return "string";
	return value->is_array() ? "array" : "object";
}

std::string quoted(std::string_view value) { return "\"" + std::string(value) + "\""; }

std::string sized(const char* origin, const char* bound, std::size_t limit, const char* unit) {
	return std::string(origin) + " to have " + bound + std::to_string(limit) + " " + unit;
}

}

const json::Value* InputReader::object(const json::Value& value) {
	if (value.is_object()) return &value;
	wrong_type("object", &value);
	return nullptr;
}

void InputReader::reject_unknown_keys(const json::Value& object, std::initializer_list<std::string_view> known) {
	std::string keys;
	int count = 0;
	for (const json::Member& member : object.members()) {
		if (member.key == "__proto__") continue;	//zod は __proto__ だけは黙って落とす
		if (std::ranges::find(known, member.key) != known.end()) continue;
		keys += (count++ == 0 ? "" : ", ") + quoted(member.key);
	}
	if (count > 0) fail("Unrecognized key" + std::string(count > 1 ? "s" : "") + ": " + keys);
}

std::optional<std::string> InputReader::text(const json::Value* value, std::optional<std::size_t> max) {
	if (value == nullptr || !value->is_string()) {
		wrong_type("string", value);
		//zod の長さの検査は、型が違っても長さのある値 (配列) には続けて当たる
		if (value != nullptr && value->is_array()) check_size(value->as_array(), 1, max);
		return std::nullopt;
	}
	std::string trimmed = text::js_trim(value->as_string());
	const std::size_t length = text::utf16_length(trimmed);
	if (length < 1) {
		fail("Too small: expected " + sized("string", ">=", 1, "characters"), false);
		return std::nullopt;
	}
	if (max && length > *max) {
		fail("Too big: expected " + sized("string", "<=", *max, "characters"), false);
		return std::nullopt;
	}
	return trimmed;
}

std::optional<std::string> InputReader::string(const json::Value* value, std::size_t min) {
	if (value == nullptr || !value->is_string()) {
		wrong_type("string", value);
		return std::nullopt;
	}
	if (text::utf16_length(value->as_string()) < min) {
		fail("Too small: expected " + sized("string", ">=", min, "characters"), false);
		return std::nullopt;
	}
	return value->as_string();
}

std::optional<std::string> InputReader::one_of(const json::Value* value, std::span<const std::string_view> options) {
	if (value != nullptr && value->is_string() && std::ranges::find(options, value->as_string()) != options.end()) return value->as_string();
	if (options.size() == 1) {
		fail("Invalid input: expected " + quoted(options.front()));
		return std::nullopt;
	}
	std::string list;
	for (const std::string_view option : options) list += (list.empty() ? "" : "|") + quoted(option);
	fail("Invalid option: expected one of " + list);
	return std::nullopt;
}

std::optional<bool> InputReader::boolean(const json::Value* value) {
	if (value != nullptr && value->is_bool()) return value->as_bool();
	wrong_type("boolean", value);
	return std::nullopt;
}

std::optional<double> InputReader::number(const json::Value* value, double min, double max) {
	//JSON の 1e400 は Infinity になり、z.number() は有限の数だけを受ける
	if (value == nullptr || !value->is_number() || !std::isfinite(value->as_number())) {
		wrong_type("number", value);
		return std::nullopt;
	}
	const double number = value->as_number();
	if (number < min) {
		fail("Too small: expected number to be >=" + text::js_number_to_string(min), false);
		return std::nullopt;
	}
	if (number > max) {
		fail("Too big: expected number to be <=" + text::js_number_to_string(max), false);
		return std::nullopt;
	}
	return number;
}

std::optional<std::int64_t> InputReader::integer(const json::Value* value, const IntegerRange& range) {
	if (value == nullptr || !value->is_number() || !std::isfinite(value->as_number())) {
		wrong_type("number", value);
		return std::nullopt;
	}
	return checked_integer(value->as_number(), range);
}

std::optional<std::int64_t> InputReader::coerced_integer(const json::Value* value, const IntegerRange& range) {
	if (value == nullptr || !value->is_string()) return integer(value, range);
	const json::Value number(text::js_string_to_number(value->as_string()));
	return integer(&number, range);
}

std::optional<std::int64_t> InputReader::checked_integer(double value, const IntegerRange& range) {
	if (std::trunc(value) != value) {
		fail("Invalid input: expected int, received number");
		return std::nullopt;
	}
	bool ok = true;
	const auto out_of_range = [&](const char* side, const char* origin, const char* bound, double limit) {
		fail(std::string(side) + ": expected " + origin + " to be " + bound + text::js_number_to_string(limit), false);
		ok = false;
	};
	if (value > MAX_SAFE_INTEGER) out_of_range("Too big", "int", "<=", MAX_SAFE_INTEGER);
	if (value < -MAX_SAFE_INTEGER) out_of_range("Too small", "int", ">=", -MAX_SAFE_INTEGER);
	const auto min = static_cast<double>(range.min);
	if (range.exclusive_min ? value <= min : value < min) out_of_range("Too small", "number", range.exclusive_min ? ">" : ">=", min);
	if (range.max && value > static_cast<double>(*range.max)) out_of_range("Too big", "number", "<=", static_cast<double>(*range.max));
	if (!ok) return std::nullopt;
	return static_cast<std::int64_t>(value);
}

const json::Value::Array* InputReader::array(const json::Value* value, std::size_t min, std::optional<std::size_t> max) {
	if (value != nullptr && value->is_array()) return &value->as_array();
	wrong_type("array", value);
	if (value != nullptr && value->is_string()) {
		const std::size_t length = text::utf16_length(value->as_string());
		if (length < min) fail("Too small: expected " + sized("string", ">=", min, "characters"), false);
		if (max && length > *max) fail("Too big: expected " + sized("string", "<=", *max, "characters"), false);
	}
	return nullptr;
}

void InputReader::check_size(const json::Value::Array& items, std::size_t min, std::optional<std::size_t> max) {
	if (items.size() < min) fail("Too small: expected " + sized("array", ">=", min, "items"), false);
	if (max && items.size() > *max) fail("Too big: expected " + sized("array", "<=", *max, "items"), false);
}

void InputReader::fail(const std::string& message, bool aborts) {
	messages_.push_back(path_fallback_.empty() ? message : (path_.empty() ? path_fallback_ : path_) + ": " + message);
	aborted_ = aborted_ || aborts;
}

void InputReader::wrong_type(std::string_view expected, const json::Value* value) {
	fail("Invalid input: expected " + std::string(expected) + ", received " + type_of(value));
}

std::string InputReader::joined() const {
	std::string out;
	for (const std::string& message : messages_) out += (out.empty() ? "" : "; ") + message;
	return out;
}

void InputReader::throw_if_failed() const {
	if (failed()) throw ApiInputError(joined());
}

}
