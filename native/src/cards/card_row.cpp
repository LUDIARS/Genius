// Domain: cards-store
#include "cards/card_row.hpp"

#include <stdexcept>
#include <string_view>

#include <portus/json.hpp>

#include "domain/card_schema.hpp"
#include "text/js_string.hpp"

namespace gn::cards {
namespace {

constexpr std::string_view COLUMN_NAMES[] = {
	"id", "domain", "visibility", "category", "situation", "judgment", "rationale", "tags", "source_ref", "source_tier",
	"confidence", "decided_by", "superseded_by", "retired_at", "discarded_at", "discard_reason", "created_at", "updated_at",
};

std::string build_columns(const std::string& prefix, const char* separator) {
	std::string out;
	for (const auto name : COLUMN_NAMES) out += (out.empty() ? "" : separator) + prefix + std::string(name);
	return out;
}

}

std::vector<std::string> decode_tags(const std::string& value, const std::string& card_id) {
	portus::Json decoded;
	try {
		decoded = portus::Json::parse(value);
	} catch (const portus::JsonError& error) {
		throw std::runtime_error("Card " + card_id + " has invalid tags JSON (" + error.what() + ")");
	}
	if (!decoded.is_array()) throw std::runtime_error("Card " + card_id + " tags must be a non-empty-string array");
	std::vector<std::string> tags;
	for (const auto& tag : decoded.items()) {
		if (!tag.is_string() || text::js_trim(tag.as_string()).empty()) {
			throw std::runtime_error("Card " + card_id + " tags must be a non-empty-string array");
		}
		tags.push_back(tag.as_string());
	}
	return tags;
}

const std::string CLONE_CARD_COLUMNS = build_columns("", ", ");

std::string qualified_clone_card_columns(const std::string& alias) { return build_columns(alias + ".", ", "); }

domain::CloneCard map_clone_card_row(const lapilli::sqlite::Statement& row, int c) {
	domain::CloneCard card;
	card.id = row.column_text(c + 0);
	card.domain = row.column_text(c + 1);
	card.visibility = row.column_text(c + 2);
	card.category = row.column_optional<std::string>(c + 3);
	card.situation = row.column_text(c + 4);
	card.judgment = row.column_text(c + 5);
	card.rationale = row.column_text(c + 6);
	card.tags = decode_tags(row.column_text(c + 7), card.id);
	card.source_ref = row.column_text(c + 8);
	card.source_tier = static_cast<int>(row.column_int64(c + 9));
	card.confidence = row.column_double(c + 10);
	card.decided_by = row.column_optional<std::string>(c + 11);
	card.superseded_by = row.column_optional<std::string>(c + 12);
	card.retired_at = row.column_optional<std::int64_t>(c + 13);
	card.discarded_at = row.column_optional<std::int64_t>(c + 14);
	const auto reason = row.column_optional<std::string>(c + 15);
	if (reason) card.discard_reason = domain::parse_discard_reason(*reason);
	card.created_at = row.column_int64(c + 16);
	card.updated_at = row.column_int64(c + 17);
	return card;
}

std::string encode_tags(const std::vector<std::string>& tags) {
	std::string out = "[";
	for (std::size_t i = 0; i < tags.size(); ++i) out += (i == 0 ? "" : ",") + text::json_stringify_string(tags[i]);
	return out + "]";
}

}
