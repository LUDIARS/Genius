// Domain: native-foundation
#include "json/value.hpp"

#include <cstdint>
#include <stdexcept>

namespace gn::json {
namespace {

std::uint64_t index_of(std::string_view key) {
	std::uint64_t value = 0;
	for (const char c : key) value = value * 10 + static_cast<std::uint64_t>(c - '0');
	return value;
}

}

bool is_array_index_key(std::string_view key) {
	if (key.empty() || key.size() > 10) return false;
	if (key.size() > 1 && key.front() == '0') return false;
	for (const char c : key) {
		if (c < '0' || c > '9') return false;
	}
	return index_of(key) <= 4294967294ULL;
}

Value Value::object() {
	Value value;
	value.data_ = Object{};
	return value;
}

bool Value::as_bool() const {
	if (!is_bool()) throw std::logic_error("json value is not a boolean");
	return std::get<bool>(data_);
}

double Value::as_number() const {
	if (!is_number()) throw std::logic_error("json value is not a number");
	return std::get<double>(data_);
}

const std::string& Value::as_string() const {
	if (!is_string()) throw std::logic_error("json value is not a string");
	return std::get<std::string>(data_);
}

const Value::Array& Value::as_array() const {
	if (!is_array()) throw std::logic_error("json value is not an array");
	return std::get<Array>(data_);
}

Value::Array& Value::as_array() {
	if (!is_array()) throw std::logic_error("json value is not an array");
	return std::get<Array>(data_);
}

const Value::Object& Value::members() const {
	if (!is_object()) throw std::logic_error("json value is not an object");
	return std::get<Object>(data_);
}

const Value* Value::find(std::string_view key) const {
	if (!is_object()) return nullptr;
	for (const auto& member : std::get<Object>(data_)) {
		if (member.key == key) return &member.value;
	}
	return nullptr;
}

Value* Value::find(std::string_view key) {
	return const_cast<Value*>(static_cast<const Value&>(*this).find(key));
}

void Value::set(std::string key, Value value) {
	if (!is_object()) throw std::logic_error("json value is not an object");
	auto& members = std::get<Object>(data_);
	for (auto& member : members) {
		if (member.key == key) {
			member.value = std::move(value);
			return;
		}
	}
	if (!is_array_index_key(key)) {
		members.push_back(Member{ std::move(key), std::move(value) });
		return;
	}
	//index の key は先頭の index 群の中で数の昇順の位置へ
	const auto index = index_of(key);
	auto position = members.begin();
	while (position != members.end() && is_array_index_key(position->key) && index_of(position->key) < index) ++position;
	members.insert(position, Member{ std::move(key), std::move(value) });
}

bool Value::operator==(const Value& other) const { return data_ == other.data_; }

}
