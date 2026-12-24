// Domain: query-retrieval
#include "query/pg_query_log_store.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "pg/session.hpp"
#include "pg/values.hpp"

namespace gn::query {
namespace {

constexpr std::int64_t MILLISECONDS_PER_DAY = 24LL * 60 * 60 * 1000;

std::optional<std::string> encode_categories(const std::optional<std::vector<std::string>>& categories) {
	if (!categories) return std::nullopt;
	json::Value::Array values;
	for (const auto& category : *categories) values.emplace_back(category);
	return json::stringify(json::Value(std::move(values)));
}

std::optional<std::vector<std::string>> decode_categories(const std::optional<std::string>& raw, const std::string& id) {
	if (!raw) return std::nullopt;
	const json::Value decoded = json::parse(*raw);
	if (!decoded.is_array()) throw std::runtime_error("query_log " + id + " contains invalid categories JSON");
	std::vector<std::string> categories;
	for (const auto& value : decoded.as_array()) {
		if (!value.is_string()) throw std::runtime_error("query_log " + id + " contains invalid categories JSON");
		categories.push_back(value.as_string());
	}
	return categories;
}

}

PgQueryLogStore::PgQueryLogStore(portus::DbPool& pool, PgQueryLogStoreOptions options)
	: pool_(pool),
	  clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)),
	  id_factory_(options.id_factory ? std::move(options.id_factory) : ids::IdFactory(ids::ulid)) {}

void PgQueryLogStore::record(const QueryLogEntry& entry) {
	pg::Params params;
	params.text(id_factory_()).text(entry.input.text).text(entry.input.domain).text(entry.input.visibility).text(encode_categories(entry.input.categories));
	if (entry.top_similarity) params.real(*entry.top_similarity);
	else params.null();
	params.integer(entry.result_count).integer(clock_());
	pg::Session session(pool_);
	session.execute(
		"INSERT INTO query_log(\n"
		"  id, text, domain, visibility, categories, top_similarity, result_count, created_at\n"
		") VALUES ($1, $2, $3, $4, $5, $6, $7, $8)",
		params.views());
}

std::int64_t PgQueryLogStore::delete_expired(std::int64_t retention_days) {
	//掛け算が int64 を超える日数も断る (Node 版は安全な整数まで受けるが、その日数では何も消えない)
	if (retention_days <= 0 || retention_days > std::numeric_limits<std::int64_t>::max() / MILLISECONDS_PER_DAY / 2) {
		throw std::invalid_argument("query log retentionDays must be a positive integer");
	}
	pg::Params params;
	params.integer(clock_() - retention_days * MILLISECONDS_PER_DAY);
	pg::Session session(pool_);
	//消した行を返させると行の上限 (1024) に掛かるので、数だけを受け取る
	const auto rows = session.query(
		"WITH deleted AS (DELETE FROM query_log WHERE created_at < $1 RETURNING 1) SELECT count(*) FROM deleted", params.views(), 1);
	if (rows.size() != 1) throw std::runtime_error("query_log delete returned no count");
	return pg::required_int(rows[0], 0, "count");
}

std::vector<QueryLogRecord> PgQueryLogStore::list(std::int64_t limit) {
	if (limit <= 0 || limit > static_cast<std::int64_t>(portus::db_max_rows)) {
		throw std::invalid_argument("query log list limit must be a positive integer up to " + std::to_string(portus::db_max_rows));
	}
	pg::Params params;
	params.integer(limit);
	pg::Session session(pool_);
	const auto rows = session.query(
		"SELECT id, text, domain, visibility, categories, top_similarity, result_count, created_at\n"
		"  FROM query_log ORDER BY created_at DESC, id COLLATE \"C\" DESC LIMIT $1",
		params.views());
	std::vector<QueryLogRecord> records;
	records.reserve(rows.size());
	for (const auto& row : rows) {
		QueryLogRecord record;
		record.id = pg::required_text(row, 0, "id");
		record.text = pg::required_text(row, 1, "text");
		record.domain = pg::optional_text(row, 2, "domain");
		record.visibility = pg::optional_text(row, 3, "visibility");
		record.categories = decode_categories(pg::optional_text(row, 4, "categories"), record.id);
		if (row.at(5)) record.top_similarity = pg::required_double(row, 5, "top_similarity");
		record.result_count = pg::required_int(row, 6, "result_count");
		record.created_at = pg::required_int(row, 7, "created_at");
		records.push_back(std::move(record));
	}
	return records;
}

}
