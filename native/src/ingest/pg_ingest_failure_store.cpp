// Domain: ingest-pipeline
#include "ingest/pg_ingest_failure_store.hpp"

#include <stdexcept>
#include <utility>

#include "pg/session.hpp"
#include "pg/values.hpp"

namespace gn::ingest {
namespace {

//" AND source = ANY($n::text[])"。sources が空なら絞らない
std::string source_filter(const std::vector<std::string>& sources, pg::Params& params, int index) {
	if (sources.empty()) return "";
	params.text_array(sources);
	return " AND source = ANY($" + std::to_string(index) + "::text[])";
}

IngestFailureRecord decode_row(const portus::DbRow& row) {
	std::string source = pg::required_text(row, 0, "source");
	if (!readers::is_source_name(source)) throw std::runtime_error("ingest_failures contains an invalid source: " + source);
	std::string error_kind = pg::required_text(row, 5, "error_kind");
	if (!is_ingest_error_kind(error_kind)) throw std::runtime_error("ingest_failures contains an invalid error kind: " + error_kind);
	IngestFailureRecord record;
	record.source = std::move(source);
	record.locator = pg::required_text(row, 1, "locator");
	record.mtime_ms = pg::required_double(row, 2, "mtime_ms");
	record.native_id = pg::optional_text(row, 3, "native_id");
	record.run_id = pg::required_text(row, 4, "run_id");
	record.error_kind = std::move(error_kind);
	record.error_message = pg::required_text(row, 6, "error_message");
	record.failed_at = pg::required_int(row, 7, "failed_at");
	record.resolved_at = pg::optional_int(row, 8, "resolved_at");
	return record;
}

}

PgIngestFailureStore::PgIngestFailureStore(portus::DbPool& pool, clock::Clock clock)
	: pool_(pool), clock_(clock ? std::move(clock) : clock::Clock(clock::now_ms)) {}

void PgIngestFailureStore::record(const IngestFailureInput& failure) {
	pg::Session session(pool_);
	pg::Params params;
	params.text(failure.source).text(failure.locator).real(failure.mtime_ms).text(failure.native_id).text(failure.run_id)
		.text(failure.error_kind).text(failure.error_message).integer(clock_());
	session.execute(
		"INSERT INTO ingest_failures(source, locator, mtime_ms, native_id, run_id, error_kind, error_message, failed_at, resolved_at)\n"
		"VALUES ($1, $2, $3, $4, $5, $6, $7, $8, NULL)\n"
		"ON CONFLICT(source, locator) DO UPDATE SET\n"
		"  mtime_ms = excluded.mtime_ms,\n"
		"  native_id = excluded.native_id,\n"
		"  run_id = excluded.run_id,\n"
		"  error_kind = excluded.error_kind,\n"
		"  error_message = excluded.error_message,\n"
		"  failed_at = excluded.failed_at,\n"
		"  resolved_at = NULL",
		params.views());
}

void PgIngestFailureStore::resolve(const std::string& source, const std::string& locator) {
	pg::Session session(pool_);
	pg::Params params;
	params.integer(clock_()).text(source).text(locator);
	session.execute("UPDATE ingest_failures SET resolved_at = $1 WHERE source = $2 AND locator = $3 AND resolved_at IS NULL", params.views());
}

std::vector<IngestFailureRecord> PgIngestFailureStore::list_unresolved(const std::vector<std::string>& sources) {
	pg::Params params;
	const std::string filter = source_filter(sources, params, 1);
	pg::Session session(pool_);
	const auto rows = session.query(
		"SELECT source, locator, mtime_ms, native_id, run_id, error_kind, error_message, failed_at, resolved_at\n"
		"  FROM ingest_failures\n"
		" WHERE resolved_at IS NULL" + filter + "\n"
		" ORDER BY failed_at ASC, source COLLATE \"C\" ASC, locator COLLATE \"C\" ASC",
		params.views());
	std::vector<IngestFailureRecord> records;
	records.reserve(rows.size());
	for (const auto& row : rows) records.push_back(decode_row(row));
	return records;
}

std::int64_t PgIngestFailureStore::count_unresolved(const std::vector<std::string>& sources) {
	pg::Params params;
	const std::string filter = source_filter(sources, params, 1);
	pg::Session session(pool_);
	const auto rows = session.query("SELECT COUNT(*) FROM ingest_failures WHERE resolved_at IS NULL" + filter, params.views(), 1);
	return pg::required_int(rows.at(0), 0, "count");
}

}
