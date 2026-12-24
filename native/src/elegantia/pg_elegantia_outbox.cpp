// Domain: elegantia-route
#include "elegantia/pg_elegantia_outbox.hpp"

#include <stdexcept>
#include <utility>

#include "domain/safe_integer.hpp"
#include "pg/session.hpp"
#include "pg/values.hpp"
#include "text/js_string.hpp"

namespace gn::elegantia {
namespace {

constexpr std::size_t MAX_LAST_ERROR_UNITS = 200;

}

PgElegantiaOutbox::PgElegantiaOutbox(portus::DbPool& pool, clock::Clock clock)
	: pool_(pool), clock_(clock ? std::move(clock) : clock::Clock(clock::now_ms)) {}

void PgElegantiaOutbox::enqueue(const std::string& card_id) {
	const std::int64_t now = clock_();
	pg::Session session(pool_);
	pg::Params params;
	params.text(card_id).integer(now).integer(now);
	session.execute(
		"INSERT INTO elegantia_outbox(card_id, state, attempts, created_at, updated_at)\n"
		"VALUES ($1, 'pending-classify', 0, $2, $3)\n"
		"ON CONFLICT(card_id) DO NOTHING",
		params.views());
}

std::vector<ElegantiaOutboxRow> PgElegantiaOutbox::list_pending(std::int64_t limit) {
	if (!domain::is_positive_safe_integer(limit)) throw std::out_of_range("Elegantia outbox limit must be a positive integer");
	pg::Session session(pool_);
	pg::Params params;
	params.integer(limit);
	//SQLite 版の ORDER BY created_at, card_id は card_id を バイト順で比べるので、COLLATE "C" で揃える
	const auto rows = session.query(
		"SELECT card_id, state, attempts FROM elegantia_outbox\n"
		"WHERE state IN ('pending-classify', 'pending-send')\n"
		"ORDER BY created_at, card_id COLLATE \"C\"\n"
		"LIMIT $1",
		params.views());
	std::vector<ElegantiaOutboxRow> pending;
	pending.reserve(rows.size());
	for (const auto& row : rows) {
		pending.push_back({
			.card_id = pg::required_text(row, 0, "card_id"),
			.state = pg::required_text(row, 1, "state"),
			.attempts = pg::required_int(row, 2, "attempts"),
		});
	}
	return pending;
}

void PgElegantiaOutbox::mark_classified(const std::string& card_id, bool yes, double probability) {
	pg::Params params;
	params.text(std::string(yes ? "pending-send" : "rejected")).real(probability).integer(clock_()).text(card_id);
	update_one(
		"UPDATE elegantia_outbox SET state = $1, probability = $2, last_error = NULL, updated_at = $3\n"
		"WHERE card_id = $4 RETURNING card_id",
		params.views(), card_id);
}

void PgElegantiaOutbox::mark_sent(const std::string& card_id, const std::string& elegantia_id) {
	const std::int64_t now = clock_();
	pg::Params params;
	params.text(elegantia_id).integer(now).integer(now).text(card_id);
	update_one(
		"UPDATE elegantia_outbox SET state = 'sent', elegantia_id = $1, last_error = NULL, sent_at = $2, updated_at = $3\n"
		"WHERE card_id = $4 RETURNING card_id",
		params.views(), card_id);
}

void PgElegantiaOutbox::mark_skipped(const std::string& card_id) {
	pg::Params params;
	params.integer(clock_()).text(card_id);
	update_one("UPDATE elegantia_outbox SET state = 'skipped', updated_at = $1 WHERE card_id = $2 RETURNING card_id", params.views(), card_id);
}

void PgElegantiaOutbox::record_failure(const std::string& card_id, ElegantiaOutboxStage stage, const std::string& error_name) {
	//`${stage}: ${errorName}`.slice(0, 200) (UTF-16 の符号単位で数える)
	const std::string last_error = text::js_slice_utf16(std::string(outbox_stage_name(stage)) + ": " + error_name, MAX_LAST_ERROR_UNITS);
	pg::Params params;
	params.text(last_error).integer(clock_()).text(card_id);
	update_one(
		"UPDATE elegantia_outbox SET attempts = attempts + 1, last_error = $1, updated_at = $2\n"
		"WHERE card_id = $3 RETURNING card_id",
		params.views(), card_id);
}

void PgElegantiaOutbox::update_one(std::string_view sql, std::vector<portus::DbText> params, const std::string& card_id) {
	pg::Session session(pool_);
	if (session.query(sql, std::move(params), 1).size() != 1) throw ElegantiaOutboxRowMissing(card_id);
}

}
