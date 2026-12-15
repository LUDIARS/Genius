#include "feedback/pg_card_feedback_repository.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "domain/safe_integer.hpp"
#include "domain/validation_error.hpp"
#include "pg/values.hpp"

namespace gn::feedback {
namespace {

using domain::CardFeedbackEntry;
using domain::CardFeedbackSummary;

const std::string& checked_rating(const std::string& rating) {
	if (std::ranges::find(domain::CARD_FEEDBACK_RATINGS, rating) == domain::CARD_FEEDBACK_RATINGS.end()) {
		throw domain::ValidationError("Invalid card feedback rating: " + rating);
	}
	return rating;
}

void add_to_summary(CardFeedbackSummary& summary, const std::string& rating, std::int64_t count) {
	if (checked_rating(rating) == "great") summary.great += count;
	else if (rating == "good") summary.good += count;
	else if (rating == "poor") summary.poor += count;
	else summary.not_in_case += count;
}

CardFeedbackEntry map_row(const portus::DbRow& row) {
	return CardFeedbackEntry{
		.id = pg::required_text(row, 0, "id"),
		.card_id = pg::required_text(row, 1, "card_id"),
		.rating = checked_rating(pg::required_text(row, 2, "rating")),
		.query_id = pg::optional_text(row, 3, "query_id"),
		.source = pg::optional_text(row, 4, "source"),
		.note = pg::optional_text(row, 5, "note"),
		.created_at = pg::required_int(row, 6, "created_at"),
	};
}

}

PgCardFeedbackRepository::PgCardFeedbackRepository(pg::Session& session, PgCardFeedbackRepositoryOptions options)
	: session_(session),
	  id_factory_(options.id_factory ? std::move(options.id_factory) : ids::IdFactory(ids::ulid)),
	  clock_(options.clock ? std::move(options.clock) : clock::Clock(clock::now_ms)) {}

CardFeedbackEntry PgCardFeedbackRepository::record(const std::string& card_id, const domain::RecordCardFeedbackInput& input) {
	const auto floor_rows = session_.query(
		"SELECT GREATEST(\n"
		"         COALESCE(feedback_reset_at, 0),\n"
		"         COALESCE((SELECT MAX(created_at) FROM card_feedback WHERE card_id = $1), 0)\n"
		"       ) AS timestamp_floor\n"
		"  FROM clone_cards WHERE id = $1",
		{ card_id });
	const std::int64_t floor = floor_rows.empty() ? 0 : pg::required_int(floor_rows[0], 0, "timestamp_floor");
	//Node 版と同じ順に呼ぶ: id → rating の検査 → 時計
	CardFeedbackEntry entry;
	entry.id = id_factory_();
	entry.card_id = card_id;
	entry.rating = checked_rating(input.rating);
	entry.query_id = input.query_id;
	entry.source = input.source;
	entry.note = input.note;
	entry.created_at = std::max(clock_(), floor + 1);
	pg::Params params;
	params.text(entry.id).text(entry.card_id).text(entry.rating).text(entry.query_id).text(entry.source).text(entry.note).integer(entry.created_at);
	session_.execute(
		"INSERT INTO card_feedback(id, card_id, rating, query_id, source, note, created_at)\n"
		"VALUES ($1, $2, $3, $4, $5, $6, $7)",
		params.views());
	return entry;
}

CardFeedbackSummary PgCardFeedbackRepository::summary(const std::string& card_id, std::optional<std::int64_t> since) {
	pg::Params params;
	params.text(card_id).integer(since.value_or(0));
	const auto rows = session_.query(
		"SELECT rating, COUNT(*) AS count\n"
		"  FROM card_feedback\n"
		" WHERE card_id = $1 AND created_at > $2\n"
		" GROUP BY rating",
		params.views());
	CardFeedbackSummary result;
	for (const auto& row : rows) add_to_summary(result, pg::required_text(row, 0, "rating"), pg::required_int(row, 1, "count"));
	return result;
}

std::map<std::string, CardFeedbackSummary> PgCardFeedbackRepository::summaries(const std::vector<std::string>& card_ids) {
	std::map<std::string, CardFeedbackSummary> result;
	if (card_ids.empty()) return result;
	std::string placeholders;
	pg::Params params;
	for (std::size_t i = 0; i < card_ids.size(); ++i) {
		placeholders += (i == 0 ? "$" : ", $") + std::to_string(i + 1);
		params.text(card_ids[i]);
	}
	const auto rows = session_.query(
		"SELECT card_id, rating, COUNT(*) AS count\n"
		"  FROM card_feedback\n"
		" WHERE card_id IN (" + placeholders + ")\n"
		" GROUP BY card_id, rating",
		params.views());
	for (const auto& row : rows) {
		add_to_summary(result[pg::required_text(row, 0, "card_id")], pg::required_text(row, 1, "rating"), pg::required_int(row, 2, "count"));
	}
	return result;
}

std::vector<CardFeedbackEntry> PgCardFeedbackRepository::recent(const std::string& card_id, std::int64_t limit) {
	if (!domain::is_positive_safe_integer(limit)) throw std::invalid_argument("card feedback list limit must be a positive integer");
	pg::Params params;
	params.text(card_id).integer(limit);
	const auto rows = session_.query(
		"SELECT id, card_id, rating, query_id, source, note, created_at FROM card_feedback\n"
		" WHERE card_id = $1 ORDER BY created_at DESC, seq DESC LIMIT $2",
		params.views());
	std::vector<CardFeedbackEntry> entries;
	entries.reserve(rows.size());
	for (const auto& row : rows) entries.push_back(map_row(row));
	return entries;
}

}
