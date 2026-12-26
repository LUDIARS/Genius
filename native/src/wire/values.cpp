// Domain: service-link
#include "wire/values.hpp"

#include <stdexcept>
#include <utility>

namespace gn::wire {

using portus::Json;

json::Value from_wire(const Json& value) {
	if (value.is_null()) return {};
	if (value.is_bool()) return value.as_bool();
	if (value.is_number()) return value.as_number();
	if (value.is_string()) return value.as_string();
	if (value.is_array()) {
		json::Value::Array items;
		items.reserve(value.items().size());
		for (const Json& item : value.items()) items.push_back(from_wire(item));
		return items;
	}
	json::Value::Object members;
	members.reserve(value.members().size());
	for (const auto& [key, member] : value.members()) members.push_back({ key, from_wire(member) });
	return json::Value::object_from(std::move(members));
}

Json to_wire(const json::Value& value) {
	if (value.is_null()) return nullptr;
	if (value.is_bool()) return value.as_bool();
	if (value.is_number()) return value.as_number();
	if (value.is_string()) return value.as_string();
	if (value.is_array()) {
		Json::Array items;
		items.reserve(value.as_array().size());
		for (const json::Value& item : value.as_array()) items.push_back(to_wire(item));
		return items;
	}
	Json::Object members;
	members.reserve(value.members().size());
	for (const json::Member& member : value.members()) members.emplace_back(member.key, to_wire(member.value));
	return Json::from_members(std::move(members));
}

json::Value chain_input(const celeritas::Request& request) {
	json::Value::Object members;
	for (const auto& [key, value] : request.params.members()) {
		if (key != "ctx") members.push_back({ key, from_wire(value) });
	}
	return json::Value::object_from(std::move(members));
}

portus::ChainContext chain_context(const celeritas::Request& request) {
	auto context = portus::parse_chain_context(request.params.at("ctx"));
	if (!context.value) throw std::logic_error("a chain request without its context");
	return *std::move(context.value);
}

}
