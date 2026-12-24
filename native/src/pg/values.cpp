// Domain: persistence-schema
//@spec 8. 人間の判断が要ること
#include "pg/values.hpp"

#include <charconv>
#include <cmath>
#include <stdexcept>
#include <system_error>

namespace gn::pg {
namespace {

const std::optional<std::string>& cell(const portus::DbRow& row, std::size_t index, const char* column) {
	if (index >= row.size()) throw std::runtime_error(std::string("PostgreSQL row has no column ") + column);
	return row[index];
}

std::int64_t parse_int(const std::string& value, const char* column) {
	std::int64_t out = 0;
	const auto* end = value.data() + value.size();
	const auto [ptr, error] = std::from_chars(value.data(), end, out);
	if (error != std::errc{} || ptr != end || value.empty()) {
		throw std::runtime_error(std::string("PostgreSQL column ") + column + " is not an integer");
	}
	return out;
}

}

std::string int_text(std::int64_t value) { return std::to_string(value); }

std::string double_text(double value) {
	if (!std::isfinite(value)) throw std::invalid_argument("PostgreSQL parameter must be a finite number");
	char buffer[64];
	const auto [ptr, error] = std::to_chars(buffer, buffer + sizeof buffer, value);
	if (error != std::errc{}) throw std::runtime_error("could not format a number for PostgreSQL");
	return std::string(buffer, ptr);
}

Params& Params::text(std::string value) {
	values_.emplace_back(std::move(value));
	return *this;
}

Params& Params::text(const std::optional<std::string>& value) {
	values_.push_back(value);
	return *this;
}

Params& Params::integer(std::int64_t value) {
	values_.emplace_back(int_text(value));
	return *this;
}

Params& Params::integer(const std::optional<std::int64_t>& value) {
	if (value) values_.emplace_back(int_text(*value));
	else values_.emplace_back(std::nullopt);
	return *this;
}

Params& Params::real(double value) {
	values_.emplace_back(double_text(value));
	return *this;
}

Params& Params::null() {
	values_.emplace_back(std::nullopt);
	return *this;
}

Params& Params::text_array(const std::vector<std::string>& values) {
	//要素はどれも二重引用符で囲み、" と \ だけを \ で逃がす (配列の綴りの規則)。NULL の要素は作らない
	std::string literal = "{";
	for (std::size_t i = 0; i < values.size(); ++i) {
		if (i > 0) literal += ',';
		literal += '"';
		for (const char c : values[i]) {
			if (c == '"' || c == '\\') literal += '\\';
			literal += c;
		}
		literal += '"';
	}
	literal += '}';
	values_.emplace_back(std::move(literal));
	return *this;
}

std::vector<portus::DbText> Params::views() const {
	std::vector<portus::DbText> out;
	out.reserve(values_.size());
	for (const auto& value : values_) {
		if (value) out.emplace_back(std::string_view(*value));
		else out.emplace_back(std::nullopt);
	}
	return out;
}

const std::string& required_text(const portus::DbRow& row, std::size_t index, const char* column) {
	const auto& value = cell(row, index, column);
	if (!value) throw std::runtime_error(std::string("PostgreSQL column ") + column + " is NULL");
	return *value;
}

std::optional<std::string> optional_text(const portus::DbRow& row, std::size_t index, const char* column) {
	return cell(row, index, column);
}

std::int64_t required_int(const portus::DbRow& row, std::size_t index, const char* column) {
	return parse_int(required_text(row, index, column), column);
}

std::optional<std::int64_t> optional_int(const portus::DbRow& row, std::size_t index, const char* column) {
	const auto& value = cell(row, index, column);
	if (!value) return std::nullopt;
	return parse_int(*value, column);
}

double required_double(const portus::DbRow& row, std::size_t index, const char* column) {
	const std::string& value = required_text(row, index, column);
	double out = 0;
	const auto* end = value.data() + value.size();
	const auto [ptr, error] = std::from_chars(value.data(), end, out);
	if (error != std::errc{} || ptr != end || value.empty() || !std::isfinite(out)) {
		throw std::runtime_error(std::string("PostgreSQL column ") + column + " is not a finite number");
	}
	return out;
}

bool required_bool(const portus::DbRow& row, std::size_t index, const char* column) {
	const std::string& value = required_text(row, index, column);
	if (value == "t") return true;
	if (value == "f") return false;
	throw std::runtime_error(std::string("PostgreSQL column ") + column + " is not a boolean");
}

}
