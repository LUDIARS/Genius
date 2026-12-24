// Domain: cards-store
#include "cards/card_revision_repository.hpp"

#include <stdexcept>

#include "cards/card_row.hpp"

namespace gn::cards {
namespace {

CardRevision map_revision_row(const lapilli::sqlite::Statement& row) {
	CardRevision revision;
	revision.id = row.column_text(0);
	revision.card_id = row.column_text(1);
	revision.changed_fields = decode_changed_fields(row.column_text(2), revision.id);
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
	const std::string origin = check_revision_input(card_id, changed_fields, changed_by);
	CardRevision revision;
	revision.id = id_factory_();
	revision.card_id = card_id;
	revision.changed_fields = changed_fields;
	revision.changed_by = origin;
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
