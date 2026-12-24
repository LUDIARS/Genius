// Domain: native-foundation
//@spec 4.6 意図した差
#include "json/stringify.hpp"

#include <cmath>

#include "text/js_number.hpp"
#include "text/js_string.hpp"

namespace gn::json {
namespace {

void write(std::string& out, const Value& value, const std::string& indent, const std::string& current) {
	if (value.is_null()) {
		out += "null";
	} else if (value.is_bool()) {
		out += value.as_bool() ? "true" : "false";
	} else if (value.is_number()) {
		const double number = value.as_number();
		out += std::isfinite(number) ? text::js_number_to_string(number) : "null";
	} else if (value.is_string()) {
		out += text::json_stringify_string(value.as_string());
	} else if (value.is_array()) {
		const auto& items = value.as_array();
		if (items.empty()) {
			out += "[]";
			return;
		}
		const std::string inner = current + indent;
		out.push_back('[');
		for (std::size_t i = 0; i < items.size(); ++i) {
			if (i > 0) out.push_back(',');
			if (!indent.empty()) out += "\n" + inner;
			write(out, items[i], indent, inner);
		}
		if (!indent.empty()) out += "\n" + current;
		out.push_back(']');
	} else {
		const auto& members = value.members();
		if (members.empty()) {
			out += "{}";
			return;
		}
		const std::string inner = current + indent;
		out.push_back('{');
		for (std::size_t i = 0; i < members.size(); ++i) {
			if (i > 0) out.push_back(',');
			if (!indent.empty()) out += "\n" + inner;
			out += text::json_stringify_string(members[i].key);
			out += indent.empty() ? ":" : ": ";
			write(out, members[i].value, indent, inner);
		}
		if (!indent.empty()) out += "\n" + current;
		out.push_back('}');
	}
}

}

std::string stringify(const Value& value) { return stringify(value, 0); }

std::string stringify(const Value& value, int indent) {
	//JS は indent を 0〜10 に切り詰める
	const int width = indent < 0 ? 0 : (indent > 10 ? 10 : indent);
	std::string out;
	write(out, value, std::string(static_cast<std::size_t>(width), ' '), "");
	return out;
}

}
