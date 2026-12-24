// Domain: distillation
#include "distill/output_check.hpp"

#include <algorithm>
#include <cmath>

#include "text/js_string.hpp"

namespace gn::distill {

IssuePath child_path(const IssuePath& path, std::string_view key) {
	IssuePath out = path;
	out.emplace_back(key);
	return out;
}

IssuePath child_path(const IssuePath& path, std::size_t index) { return child_path(path, std::to_string(index)); }

void OutputCheck::add(IssuePath path, std::string code, std::vector<json::Value> values) {
	issues_.push_back({ std::move(path), std::move(code), std::move(values) });
}

void OutputCheck::throw_if_failed() {
	if (issues_.empty()) return;
	throw SchemaError(std::move(issues_));
}

const json::Value* OutputCheck::object(const json::Value* value, const IssuePath& path) {
	if (value != nullptr && value->is_object()) return value;
	add(path, "invalid_type");
	return nullptr;
}

void OutputCheck::reject_unknown_keys(const json::Value& object, const IssuePath& path, std::initializer_list<std::string_view> known) {
	const bool unknown = std::any_of(object.members().begin(), object.members().end(), [&](const json::Member& member) {
		return std::find(known.begin(), known.end(), member.key) == known.end();
	});
	if (unknown) add(path, "unrecognized_keys");
}

const json::Value* OutputCheck::array(const json::Value* value, const IssuePath& path) {
	if (value != nullptr && value->is_array()) return value;
	add(path, "invalid_type");
	return nullptr;
}

std::optional<std::string> OutputCheck::one_of(const json::Value* value, const IssuePath& path, const std::vector<std::string>& options) {
	if (value != nullptr && value->is_string() && std::find(options.begin(), options.end(), value->as_string()) != options.end()) {
		return value->as_string();
	}
	add(path, "invalid_value", std::vector<json::Value>(options.begin(), options.end()));
	return std::nullopt;
}

std::optional<std::string> OutputCheck::text(const json::Value* value, const IssuePath& path, std::size_t min, std::optional<std::size_t> max) {
	if (value == nullptr || !value->is_string()) {
		add(path, "invalid_type");
		return std::nullopt;
	}
	std::string trimmed = text::js_trim(value->as_string());
	const std::size_t length = text::utf16_length(trimmed);
	if (length < min) {
		add(path, "too_small");
		return std::nullopt;
	}
	if (max && length > *max) {
		add(path, "too_big");
		return std::nullopt;
	}
	return trimmed;
}

std::optional<bool> OutputCheck::boolean(const json::Value* value, const IssuePath& path) {
	if (value != nullptr && value->is_bool()) return value->as_bool();
	add(path, "invalid_type");
	return std::nullopt;
}

std::optional<double> OutputCheck::number(const json::Value* value, const IssuePath& path, double min, double max) {
	if (value == nullptr || !value->is_number() || !std::isfinite(value->as_number())) {
		add(path, "invalid_type");
		return std::nullopt;
	}
	const double number = value->as_number();
	if (number < min) {
		add(path, "too_small");
		return std::nullopt;
	}
	if (number > max) {
		add(path, "too_big");
		return std::nullopt;
	}
	return number;
}

}
