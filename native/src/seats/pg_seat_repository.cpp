#include "seats/pg_seat_repository.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "cards/active_card_sql.hpp"
#include "domain/safe_integer.hpp"
#include "domain/validation_error.hpp"
#include "pg/values.hpp"

namespace gn::seats {
namespace {

constexpr const char* PROPOSAL_COLUMNS = "card_id, proposed_seat, confidence, status, decided_seat, decided_by, decided_at, created_at";

const std::string& checked_seat(const std::string& seat) {
	if (std::ranges::find(domain::JUDGMENT_SEATS, seat) == domain::JUDGMENT_SEATS.end()) {
		throw domain::ValidationError("Invalid judgment seat: " + seat);
	}
	return seat;
}

std::optional<std::string> nullable_seat(std::optional<std::string> seat) {
	if (seat) checked_seat(*seat);
	return seat;
}

domain::SeatProposal map_proposal(const portus::DbRow& row) {
	std::string status = pg::required_text(row, 3, "status");
	if (std::ranges::find(domain::SEAT_PROPOSAL_STATUSES, status) == domain::SEAT_PROPOSAL_STATUSES.end()) {
		throw domain::ValidationError("Invalid seat proposal status: " + status);
	}
	return domain::SeatProposal{
		.card_id = pg::required_text(row, 0, "card_id"),
		.proposed_seat = nullable_seat(pg::optional_text(row, 1, "proposed_seat")),
		.confidence = pg::required_double(row, 2, "confidence"),
		.status = std::move(status),
		.decided_seat = nullable_seat(pg::optional_text(row, 4, "decided_seat")),
		.decided_by = pg::optional_text(row, 5, "decided_by"),
		.decided_at = pg::optional_int(row, 6, "decided_at"),
		.created_at = pg::required_int(row, 7, "created_at"),
	};
}

}

PgSeatRepository::PgSeatRepository(pg::Session& session, clock::Clock clock)
	: session_(session), clock_(clock ? std::move(clock) : clock::Clock(clock::now_ms)) {}

std::vector<UnclassifiedCardRow> PgSeatRepository::list_unclassified(std::int64_t limit) {
	if (!domain::is_positive_safe_integer(limit)) throw std::out_of_range("seat proposal limit must be a positive integer");
	pg::Params params;
	params.integer(limit);
	const auto rows = session_.query(
		"SELECT id, situation, judgment, visibility\n"
		"  FROM clone_cards\n"
		" WHERE " + cards::active_card_clause() + "\n"
		"   AND id NOT IN (SELECT card_id FROM card_seats)\n"
		"   AND id NOT IN (SELECT card_id FROM card_seat_proposals)\n"
		" ORDER BY created_at ASC, id COLLATE \"C\" ASC\n"
		" LIMIT $1",
		params.views());
	std::vector<UnclassifiedCardRow> result;
	result.reserve(rows.size());
	for (const auto& row : rows) {
		result.push_back(UnclassifiedCardRow{
			.id = pg::required_text(row, 0, "id"),
			.situation = pg::required_text(row, 1, "situation"),
			.judgment = pg::required_text(row, 2, "judgment"),
			.visibility = pg::required_text(row, 3, "visibility"),
		});
	}
	return result;
}

bool PgSeatRepository::insert_proposal(const std::string& card_id, const std::optional<std::string>& seat, double confidence) {
	pg::Params params;
	params.text(card_id).text(seat).real(confidence).integer(clock_());
	const auto rows = session_.query(
		"INSERT INTO card_seat_proposals(card_id, proposed_seat, confidence, status, created_at)\n"
		"VALUES ($1, $2, $3, 'proposed', $4)\n"
		"ON CONFLICT(card_id) DO NOTHING\n"
		"RETURNING card_id",
		params.views());
	return rows.size() == 1;
}

std::optional<domain::SeatProposal> PgSeatRepository::get_proposal(const std::string& card_id) {
	const auto rows = session_.query(std::string("SELECT ") + PROPOSAL_COLUMNS + " FROM card_seat_proposals WHERE card_id = $1", { card_id });
	if (rows.empty()) return std::nullopt;
	return map_proposal(rows[0]);
}

std::vector<domain::SeatProposal> PgSeatRepository::list_proposals(const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset) {
	pg::Params params;
	params.text(status).integer(limit).integer(offset);
	const auto rows = session_.query(
		std::string("SELECT ") + PROPOSAL_COLUMNS + " FROM card_seat_proposals\n"
		" WHERE ($1::text IS NULL OR status = $1::text)\n"
		" ORDER BY created_at ASC, card_id COLLATE \"C\" ASC\n"
		" LIMIT $2 OFFSET $3",
		params.views());
	std::vector<domain::SeatProposal> result;
	result.reserve(rows.size());
	for (const auto& row : rows) result.push_back(map_proposal(row));
	return result;
}

void PgSeatRepository::apply_decision(const std::string& card_id, const std::string& status, const std::optional<std::string>& decided_seat,
	const std::optional<std::string>& card_seat, const std::string& decided_by) {
	const std::int64_t now = clock_();
	session_.transaction([&] {
		pg::Params update;
		update.text(status).text(decided_seat).text(decided_by).integer(now).text(card_id);
		const auto changed = session_.query(
			"UPDATE card_seat_proposals\n"
			"   SET status = $1, decided_seat = $2, decided_by = $3, decided_at = $4\n"
			" WHERE card_id = $5 AND status = 'proposed'\n"
			"RETURNING card_id",
			update.views());
		if (changed.size() != 1) throw std::runtime_error("Seat proposal for " + card_id + " is no longer pending");
		if (!card_seat) {
			session_.execute("DELETE FROM card_seats WHERE card_id = $1", { card_id });
			return;
		}
		pg::Params upsert;
		upsert.text(card_id).text(*card_seat).text(decided_by).integer(now);
		session_.execute(
			"INSERT INTO card_seats(card_id, seat, confirmed_by, confirmed_at) VALUES ($1, $2, $3, $4)\n"
			"ON CONFLICT(card_id) DO UPDATE SET\n"
			"  seat = excluded.seat, confirmed_by = excluded.confirmed_by,\n"
			"  confirmed_at = excluded.confirmed_at",
			upsert.views());
	});
}

std::optional<domain::CardSeat> PgSeatRepository::get_seat(const std::string& card_id) {
	const auto rows = session_.query("SELECT card_id, seat, confirmed_by, confirmed_at FROM card_seats WHERE card_id = $1", { card_id });
	if (rows.empty()) return std::nullopt;
	return domain::CardSeat{
		.card_id = pg::required_text(rows[0], 0, "card_id"),
		.seat = checked_seat(pg::required_text(rows[0], 1, "seat")),
		.confirmed_by = pg::required_text(rows[0], 2, "confirmed_by"),
		.confirmed_at = pg::required_int(rows[0], 3, "confirmed_at"),
	};
}

std::map<std::string, std::string> PgSeatRepository::seats_of(const std::vector<std::string>& card_ids) {
	std::map<std::string, std::string> result;
	if (card_ids.empty()) return result;
	std::string placeholders;
	pg::Params params;
	for (std::size_t i = 0; i < card_ids.size(); ++i) {
		placeholders += (i == 0 ? "$" : ", $") + std::to_string(i + 1);
		params.text(card_ids[i]);
	}
	const auto rows = session_.query("SELECT card_id, seat FROM card_seats WHERE card_id IN (" + placeholders + ")", params.views());
	for (const auto& row : rows) result.emplace(pg::required_text(row, 0, "card_id"), checked_seat(pg::required_text(row, 1, "seat")));
	return result;
}

SeatCoverage PgSeatRepository::coverage() {
	const auto count = [this](const std::string& sql) { return pg::required_int(session_.query(sql).at(0), 0, "count"); };
	const std::string active = cards::active_card_clause("c");
	return SeatCoverage{
		.active_cards = count("SELECT COUNT(*) AS count FROM clone_cards c WHERE " + active),
		.seated = count("SELECT COUNT(*) AS count FROM card_seats s JOIN clone_cards c ON c.id = s.card_id WHERE " + active),
		.confirmed_no_seat = count(
			"SELECT COUNT(*) AS count FROM card_seat_proposals p JOIN clone_cards c ON c.id = p.card_id\n"
			" WHERE " + active + " AND p.status = 'confirmed' AND p.decided_seat IS NULL"),
		.pending_proposals = count("SELECT COUNT(*) AS count FROM card_seat_proposals WHERE status = 'proposed'"),
	};
}

}
