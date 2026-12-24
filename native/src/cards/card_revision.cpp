// Domain: cards-store
#include "cards/card_revision.hpp"

#include <stdexcept>

#include <portus/json.hpp>

#include "domain/card_schema.hpp"
#include "text/js_string.hpp"

namespace gn::cards {

std::string check_revision_input(const std::string& card_id, const std::vector<std::string>& changed_fields, const std::string& changed_by) {
	if (text::js_trim(card_id).empty()) throw std::invalid_argument("revision cardId must not be empty");
	if (changed_fields.empty()) throw std::invalid_argument("revision changedFields must not be empty");
	for (const auto& field : changed_fields) {
		if (text::js_trim(field).empty()) throw std::invalid_argument("revision changedFields must not contain empty names");
	}
	return domain::parse_card_change_origin(changed_by);
}

std::vector<std::string> decode_changed_fields(const std::string& value, const std::string& revision_id) {
	portus::Json decoded;
	try {
		decoded = portus::Json::parse(value);
	} catch (const portus::JsonError& error) {
		throw std::runtime_error("Revision " + revision_id + " has invalid changed_fields JSON (" + error.what() + ")");
	}
	if (!decoded.is_array()) throw std::runtime_error("Revision " + revision_id + " changed_fields must be a string array");
	std::vector<std::string> fields;
	for (const auto& field : decoded.items()) {
		if (!field.is_string()) throw std::runtime_error("Revision " + revision_id + " changed_fields must be a string array");
		fields.push_back(field.as_string());
	}
	return fields;
}

}
