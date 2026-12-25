// Domain: ingest-pipeline
#include "ingest/pg_ingest_run_store.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "pg/session.hpp"
#include "pg/values.hpp"

namespace gn::ingest {
namespace {

std::string join_sources(const std::vector<std::string>& sources) {
	std::string joined;
	for (const auto& source : sources) {
		if (!joined.empty()) joined += ",";
		joined += source;
	}
	return joined;
}

std::vector<std::string> parse_sources(const std::string& raw) {
	std::vector<std::string> values;
	std::size_t start = 0;
	while (start <= raw.size()) {
		const std::size_t comma = raw.find(',', start);
		const std::size_t end = comma == std::string::npos ? raw.size() : comma;
		if (end > start) values.push_back(raw.substr(start, end - start));
		if (comma == std::string::npos) break;
		start = comma + 1;
	}
	for (const auto& value : values) {
		if (!readers::is_source_name(value)) throw std::runtime_error("distill_runs contains invalid source list: " + raw);
	}
	return values;
}

void require_changed_one(const std::vector<portus::DbRow>& rows, const std::string& id) {
	if (rows.size() != 1) throw std::runtime_error("Unknown ingest run: " + id);
}

}

PgIngestRunStore::PgIngestRunStore(portus::DbPool& pool, PgIngestRunStoreOptions options)
	: pool_(pool),
	  clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)),
	  id_factory_(options.id_factory ? std::move(options.id_factory) : ids::IdFactory(ids::ulid)) {}

IngestRunRecord PgIngestRunStore::create(const std::vector<std::string>& sources) {
	IngestRunRecord record{
		.id = id_factory_(),
		.sources = sources,
		.status = std::string(RUN_RUNNING),
		.totals = {},
		.failed_documents = 0,
		.elegantia = std::nullopt,
		.started_at = clock_(),
		.finished_at = std::nullopt,
		.error = std::nullopt,
	};
	pg::Session session(pool_);
	pg::Params params;
	params.text(record.id).text(join_sources(sources)).integer(record.started_at)
		.text(encode_run_notes({ .status = record.status, .error = std::nullopt, .failed_documents = 0, .elegantia = std::nullopt }));
	session.execute(
		"INSERT INTO distill_runs(id, source, files_processed, cards_created, cards_merged, skipped, started_at, finished_at, notes)\n"
		"VALUES ($1, $2, 0, 0, 0, 0, $3, NULL, $4)",
		params.views());
	return record;
}

void PgIngestRunStore::progress(const std::string& id, const IngestTotals& totals) {
	pg::Session session(pool_);
	pg::Params params;
	params.integer(totals.files_processed).integer(totals.cards_created).integer(totals.cards_merged).integer(totals.skipped).text(id);
	require_changed_one(session.query(
		"UPDATE distill_runs SET files_processed = $1, cards_created = $2, cards_merged = $3, skipped = $4\n"
		" WHERE id = $5 RETURNING id",
		params.views()), id);
}

void PgIngestRunStore::finish(const std::string& id, const IngestTotals& totals, std::string_view status, std::int64_t failed_documents,
	const std::optional<IngestElegantiaStats>& elegantia) {
	if (status != RUN_COMPLETED && status != RUN_COMPLETED_WITH_ERRORS) {
		throw std::invalid_argument("ingest run finish status must be completed or completed-with-errors");
	}
	update_finished(id, totals, { .status = std::string(status), .error = std::nullopt, .failed_documents = failed_documents, .elegantia = elegantia });
}

void PgIngestRunStore::fail(const std::string& id, const IngestTotals& totals, const std::string& error, std::int64_t failed_documents) {
	update_finished(id, totals, { .status = std::string(RUN_FAILED), .error = error, .failed_documents = failed_documents, .elegantia = std::nullopt });
}

std::optional<IngestRunRecord> PgIngestRunStore::get(const std::string& id) {
	pg::Session session(pool_);
	pg::Params params;
	params.text(id);
	const auto rows = session.query(
		"SELECT id, source, files_processed, cards_created, cards_merged, skipped, started_at, finished_at, notes\n"
		"  FROM distill_runs WHERE id = $1",
		params.views(), 1);
	if (rows.empty()) return std::nullopt;
	const auto& row = rows[0];
	std::string run_id = pg::required_text(row, 0, "id");
	RunNotes notes = decode_run_notes(pg::optional_text(row, 8, "notes"), run_id);
	return IngestRunRecord{
		.id = run_id,
		.sources = parse_sources(pg::required_text(row, 1, "source")),
		.status = std::move(notes.status),
		.totals = {
			.files_processed = pg::required_int(row, 2, "files_processed"),
			.cards_created = pg::required_int(row, 3, "cards_created"),
			.cards_merged = pg::required_int(row, 4, "cards_merged"),
			.skipped = pg::required_int(row, 5, "skipped"),
		},
		.failed_documents = notes.failed_documents,
		.elegantia = notes.elegantia,
		.started_at = pg::required_int(row, 6, "started_at"),
		.finished_at = pg::optional_int(row, 7, "finished_at"),
		.error = std::move(notes.error),
	};
}

std::vector<std::string> PgIngestRunStore::fail_unfinished(const std::vector<std::string>& active, const std::string& error) {
	pg::Session session(pool_);
	return session.transaction([&] {
		const auto rows = session.query(
			"SELECT id, (SELECT count(*) FROM ingest_failures WHERE run_id = distill_runs.id)\n"
			"  FROM distill_runs WHERE finished_at IS NULL ORDER BY started_at, id FOR UPDATE");
		std::vector<std::string> ids;
		for (const auto& row : rows) {
			std::string id = pg::required_text(row, 0, "id");
			if (std::ranges::find(active, id) != active.end()) continue;
			//起動を止めないよう、残った notes は読まない (壊れていても閉じられる)
			const RunNotes notes{
				.status = std::string(RUN_FAILED),
				.error = error,
				.failed_documents = pg::required_int(row, 1, "failed_documents"),
				.elegantia = std::nullopt,
			};
			pg::Params params;
			params.integer(clock_()).text(encode_run_notes(notes)).text(id);
			session.execute("UPDATE distill_runs SET finished_at = $1, notes = $2 WHERE id = $3", params.views());
			ids.push_back(std::move(id));
		}
		return ids;
	});
}

void PgIngestRunStore::update_finished(const std::string& id, const IngestTotals& totals, const RunNotes& notes) {
	pg::Session session(pool_);
	pg::Params params;
	params.integer(totals.files_processed).integer(totals.cards_created).integer(totals.cards_merged).integer(totals.skipped)
		.integer(clock_()).text(encode_run_notes(notes)).text(id);
	require_changed_one(session.query(
		"UPDATE distill_runs SET files_processed = $1, cards_created = $2, cards_merged = $3, skipped = $4,\n"
		"       finished_at = $5, notes = $6\n"
		" WHERE id = $7 RETURNING id",
		params.views()), id);
}

}
