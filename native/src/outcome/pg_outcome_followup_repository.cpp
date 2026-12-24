// Domain: judgment-outcome
#include "outcome/pg_outcome_followup_repository.hpp"

#include <stdexcept>
#include <utility>

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"
#include "cards/pg_card_row.hpp"
#include "domain/safe_integer.hpp"
#include "pg/values.hpp"

namespace gn::outcome {

PgOutcomeFollowupRepository::PgOutcomeFollowupRepository(pg::Session& session, clock::Clock clock)
	: session_(session), clock_(clock ? std::move(clock) : clock::Clock(clock::now_ms)) {}

std::vector<domain::CloneCard> PgOutcomeFollowupRepository::list_due(const FollowupWindow& window, std::int64_t limit) {
	if (!domain::is_positive_safe_integer(limit)) throw std::out_of_range("follow-up limit must be a positive integer");
	pg::Params params;
	params.integer(window.decided_from).integer(window.decided_to).integer(limit);
	//並びの id は SQLite の BINARY と同じバイト順
	const auto rows = session_.query(
		"SELECT " + cards::CLONE_CARD_COLUMNS + "\n"
		"  FROM clone_cards\n"
		" WHERE " + cards::active_card_clause() + "\n"
		"   AND created_at BETWEEN $1 AND $2\n"
		"   AND id NOT IN (SELECT card_id FROM card_outcomes)\n"
		"   AND id NOT IN (SELECT card_id FROM card_outcome_followups)\n"
		" ORDER BY created_at ASC, id COLLATE \"C\" ASC\n"
		" LIMIT $3",
		params.views());
	std::vector<domain::CloneCard> cards;
	cards.reserve(rows.size());
	for (const auto& row : rows) cards.push_back(cards::map_pg_clone_card_row(row));
	return cards;
}

void PgOutcomeFollowupRepository::mark_asked(const std::string& card_id, const std::string& discord_message_id) {
	pg::Params params;
	params.text(card_id).text(discord_message_id).integer(clock_());
	session_.execute(
		"INSERT INTO card_outcome_followups(card_id, discord_message_id, asked_at, answered_at)\n"
		"VALUES ($1, $2, $3, NULL)",
		params.views());
}

std::optional<OutcomeFollowup> PgOutcomeFollowupRepository::find_by_discord_message_id(const std::string& discord_message_id) {
	const auto rows = session_.query(
		"SELECT card_id, discord_message_id, asked_at, answered_at FROM card_outcome_followups WHERE discord_message_id = $1",
		{ discord_message_id });
	if (rows.empty()) return std::nullopt;
	return OutcomeFollowup{
		.card_id = pg::required_text(rows[0], 0, "card_id"),
		.discord_message_id = pg::required_text(rows[0], 1, "discord_message_id"),
		.asked_at = pg::required_int(rows[0], 2, "asked_at"),
		.answered_at = pg::optional_int(rows[0], 3, "answered_at"),
	};
}

void PgOutcomeFollowupRepository::mark_answered(const std::string& card_id) {
	pg::Params params;
	params.integer(clock_()).text(card_id);
	session_.execute("UPDATE card_outcome_followups SET answered_at = $1 WHERE card_id = $2 AND answered_at IS NULL", params.views());
}

std::optional<std::int64_t> PgOutcomeFollowupRepository::earliest_outstanding_asked_at() {
	const auto rows = session_.query("SELECT MIN(asked_at) AS earliest FROM card_outcome_followups WHERE answered_at IS NULL");
	return pg::optional_int(rows.at(0), 0, "earliest");
}

}
