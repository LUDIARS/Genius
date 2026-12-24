// Domain: ingest-pipeline
#include "ingest/pg_ingest_state_store.hpp"

#include <utility>

#include "pg/session.hpp"
#include "pg/values.hpp"
#include "readers/cursor.hpp"

namespace gn::ingest {

PgIngestStateStore::PgIngestStateStore(portus::DbPool& pool, clock::Clock clock)
	: pool_(pool), clock_(clock ? std::move(clock) : clock::Clock(clock::now_ms)) {}

std::optional<readers::ReaderCursor> PgIngestStateStore::get(const std::string& source) {
	pg::Session session(pool_);
	pg::Params params;
	params.text(source);
	const auto rows = session.query("SELECT cursor FROM ingest_state WHERE source = $1", params.views(), 1);
	std::optional<std::string> serialized;
	if (!rows.empty()) serialized = pg::required_text(rows[0], 0, "cursor");
	return readers::parse_reader_cursor(source, serialized);
}

void PgIngestStateStore::set(const std::string& source, const readers::ReaderCursor& cursor) {
	pg::Session session(pool_);
	pg::Params params;
	params.text(source).text(readers::serialize_reader_cursor(cursor)).integer(clock_());
	session.execute(
		"INSERT INTO ingest_state(source, cursor, updated_at) VALUES ($1, $2, $3)\n"
		"ON CONFLICT(source) DO UPDATE SET cursor = excluded.cursor, updated_at = excluded.updated_at",
		params.views());
}

}
