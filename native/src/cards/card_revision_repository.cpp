#include "cards/card_revision_repository.hpp"

#include <stdexcept>

#include <portus/json.hpp>

#include "cards/card_row.hpp"
#include "domain/card_schema.hpp"
#include "text/js_string.hpp"

namespace gn::cards {
namespace {

CardRevision map_revision_row(const lapilli::sqlite::Statement& row) {
	CardRevision revision;
	revision.id = row.column_text(0);
	revision.card_id = row.column_text(1);
	portus::Json decoded;
	try {
		decoded = portus::Json::parse(row.column_text(2));
	} catch (const portus::JsonError& error) {
		throw std::runtime_error("Revision " + revision.id + " has invalid changed_fields JSON (" + error.what() + ")");
	}
	if (!decoded.is_array()) throw std::runtime_error("Revision " + revision.id + " changed_fields must be a string array");
	for (const auto& field : decoded.items()) {
		if (!field.is_string()) throw std::runtime_error("Revision " + revision.id + " changed_fields must be a string array");
		revision.changed_fields.push_back(field.as_string());
	}
	revision.changed_by = row.column_text(3);
	revision.changed_at = row.column_int64(4);
	return revision;
}

}

CardRevisionRepository::CardRevisionRepository(lapilli::sqlite::Database& database, CardRevisionRepositoryOptions options)
	: database_(database),
	  id_factory_(options.id_factory ? std::move(options.id_factory) : ids::IdFactory(ids::ulid)),
	  clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)) {}

CardRevision CardRevisionRepository::record(const std::string& card_id, const std::vector<std::string>& changed_fields, const std::string& changed_by) {
	if (text::js_trim(card_id).empty()) throw std::invalid_argument("revision cardId must not be empty");
	if (changed_fields.empty()) throw std::invalid_argument("revision changedFields must not be empty");
	for (const auto& field : changed_fields) {
		if (text::js_trim(field).empty()) throw std::invalid_argument("revision changedFields must not contain empty names");
	}
	CardRevision revision;
	revision.id = id_factory_();
	revision.card_id = card_id;
	revision.changed_fields = changed_fields;
	revision.changed_by = domain::parse_card_change_origin(changed_by);
	revision.changed_at = clock_();
	auto statement = database_.prepare(
		"INSERT INTO clone_card_revisions(id, card_id, changed_fields, changed_by, changed_at)\n"
		"VALUES (?, ?, ?, ?, ?)");
	statement.bind_all(revision.id, revision.card_id, encode_tags(revision.changed_fields), revision.changed_by, revision.changed_at);
	statement.run();
	return revision;
}

std::vector<CardRevision> CardRevisionRepository::list_by_card(const std::string& card_id) {
	auto statement = database_.prepare(
		"SELECT id, card_id, changed_fields, changed_by, changed_at\n"
		"  FROM clone_card_revisions WHERE card_id = ?\n"
		" ORDER BY changed_at ASC, rowid ASC");
	statement.bind_all(card_id);
	std::vector<CardRevision> revisions;
	statement.for_each([&](const lapilli::sqlite::Statement& row) { revisions.push_back(map_revision_row(row)); });
	return revisions;
}

}
