// Domain: cards-store
#include "cards/pg_card_revision_repository.hpp"

#include <utility>

#include "cards/card_row.hpp"
#include "pg/values.hpp"

namespace gn::cards {

PgCardRevisionRepository::PgCardRevisionRepository(pg::Session& session, PgCardRevisionRepositoryOptions options)
	: session_(session),
	  id_factory_(options.id_factory ? std::move(options.id_factory) : ids::IdFactory(ids::ulid)),
	  clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)) {}

CardRevision PgCardRevisionRepository::record(const std::string& card_id, const std::vector<std::string>& changed_fields, const std::string& changed_by) {
	const std::string origin = check_revision_input(card_id, changed_fields, changed_by);
	CardRevision revision;
	revision.id = id_factory_();
	revision.card_id = card_id;
	revision.changed_fields = changed_fields;
	revision.changed_by = origin;
	revision.changed_at = clock_();
	pg::Params params;
	params.text(revision.id).text(revision.card_id).text(encode_tags(revision.changed_fields)).text(revision.changed_by).integer(revision.changed_at);
	session_.execute(
		"INSERT INTO clone_card_revisions(id, card_id, changed_fields, changed_by, changed_at)\n"
		"VALUES ($1, $2, $3, $4, $5)",
		params.views());
	return revision;
}

std::vector<CardRevision> PgCardRevisionRepository::list_by_card(const std::string& card_id) {
	const auto rows = session_.query(
		"SELECT id, card_id, changed_fields, changed_by, changed_at\n"
		"  FROM clone_card_revisions WHERE card_id = $1\n"
		" ORDER BY changed_at ASC, seq ASC",
		{ card_id });
	std::vector<CardRevision> revisions;
	revisions.reserve(rows.size());
	for (const auto& row : rows) {
		CardRevision revision;
		revision.id = pg::required_text(row, 0, "id");
		revision.card_id = pg::required_text(row, 1, "card_id");
		revision.changed_fields = decode_changed_fields(pg::required_text(row, 2, "changed_fields"), revision.id);
		revision.changed_by = pg::required_text(row, 3, "changed_by");
		revision.changed_at = pg::required_int(row, 4, "changed_at");
		revisions.push_back(std::move(revision));
	}
	return revisions;
}

}
