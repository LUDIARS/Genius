#include "outcome/pg_card_outcome_repository.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "cards/active_card_sql.hpp"
#include "domain/validation_error.hpp"
#include "pg/values.hpp"

namespace gn::outcome {
namespace {

constexpr const char* OUTCOME_COLUMNS = "card_id, adopted_decision, actual_result, verdict, recorded_by, recorded_via, recorded_at";

template <std::size_t N>
void require_in(const std::string& value, const std::array<std::string_view, N>& vocabulary, const char* field) {
	if (std::ranges::find(vocabulary, value) == vocabulary.end()) {
		throw domain::ValidationError(std::string("card outcome ") + field + " is outside the vocabulary");
	}
}

domain::CardOutcome map_row(const portus::DbRow& row) {
	auto outcome = domain::to_card_outcome(domain::CardOutcomeRow{
		.card_id = pg::required_text(row, 0, "card_id"),
		.adopted_decision = pg::required_text(row, 1, "adopted_decision"),
		.actual_result = pg::required_text(row, 2, "actual_result"),
		.verdict = pg::required_text(row, 3, "verdict"),
		.recorded_by = pg::required_text(row, 4, "recorded_by"),
		.recorded_via = pg::required_text(row, 5, "recorded_via"),
		.recorded_at = pg::required_int(row, 6, "recorded_at"),
	});
	return std::move(*outcome);
}

}

PgCardOutcomeRepository::PgCardOutcomeRepository(pg::Session& session, clock::Clock clock)
	: session_(session), clock_(clock ? std::move(clock) : clock::Clock(clock::now_ms)) {}

domain::CardOutcome PgCardOutcomeRepository::upsert(const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via) {
	require_in(input.verdict, domain::OUTCOME_VERDICTS, "verdict");
	require_in(via, domain::OUTCOME_RECORDED_VIA, "recordedVia");
	pg::Params params;
	params.text(card_id).text(input.adopted_decision).text(input.actual_result).text(input.verdict).text(input.recorded_by).text(via).integer(clock_());
	session_.execute(
		"INSERT INTO card_outcomes(\n"
		"  card_id, adopted_decision, actual_result, verdict, recorded_by, recorded_via, recorded_at\n"
		") VALUES ($1, $2, $3, $4, $5, $6, $7)\n"
		"ON CONFLICT(card_id) DO UPDATE SET\n"
		"  adopted_decision = excluded.adopted_decision,\n"
		"  actual_result    = excluded.actual_result,\n"
		"  verdict          = excluded.verdict,\n"
		"  recorded_by      = excluded.recorded_by,\n"
		"  recorded_via     = excluded.recorded_via,\n"
		"  recorded_at      = excluded.recorded_at",
		params.views());
	auto stored = get(card_id);
	if (!stored) throw std::runtime_error("Outcome was not stored for card " + card_id);
	return std::move(*stored);
}

std::optional<domain::CardOutcome> PgCardOutcomeRepository::get(const std::string& card_id) {
	const auto rows = session_.query(std::string("SELECT ") + OUTCOME_COLUMNS + " FROM card_outcomes WHERE card_id = $1", { card_id });
	if (rows.empty()) return std::nullopt;
	return map_row(rows[0]);
}

std::map<std::string, domain::CardOutcome> PgCardOutcomeRepository::get_many(const std::vector<std::string>& card_ids) {
	std::map<std::string, domain::CardOutcome> result;
	if (card_ids.empty()) return result;
	std::string placeholders;
	pg::Params params;
	for (std::size_t i = 0; i < card_ids.size(); ++i) {
		placeholders += (i == 0 ? "$" : ", $") + std::to_string(i + 1);
		params.text(card_ids[i]);
	}
	const auto rows = session_.query(std::string("SELECT ") + OUTCOME_COLUMNS + " FROM card_outcomes WHERE card_id IN (" + placeholders + ")", params.views());
	for (const auto& row : rows) {
		auto outcome = map_row(row);
		std::string key = outcome.card_id;
		result.emplace(std::move(key), std::move(outcome));
	}
	return result;
}

std::vector<OutcomeStatRow> PgCardOutcomeRepository::stat_rows(const OutcomeStatsFilter& filter) {
	pg::Params params;
	params.integer(filter.from).integer(filter.to);
	const auto rows = session_.query(
		"SELECT s.seat AS seat, o.verdict AS verdict, COUNT(*) AS count\n"
		"  FROM card_outcomes o\n"
		"  JOIN clone_cards c ON c.id = o.card_id\n"
		"  LEFT JOIN card_seats s ON s.card_id = o.card_id\n"
		" WHERE " + cards::not_discarded_condition("c") + "\n"
		"   AND ($1::bigint IS NULL OR c.created_at >= $1::bigint)\n"
		"   AND ($2::bigint IS NULL OR c.created_at < $2::bigint)\n"
		" GROUP BY s.seat, o.verdict",
		params.views());
	std::vector<OutcomeStatRow> result;
	result.reserve(rows.size());
	for (const auto& row : rows) {
		result.push_back(OutcomeStatRow{
			.seat = pg::optional_text(row, 0, "seat"),
			.verdict = pg::required_text(row, 1, "verdict"),
			.count = pg::required_int(row, 2, "count"),
		});
	}
	return result;
}

}
