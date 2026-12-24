// Domain: judgment-outcome
#include "outcome/pg_outcome_proposal_repository.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "cards/active_card_sql.hpp"
#include "cards/card_row.hpp"
#include "cards/pg_card_row.hpp"
#include "domain/outcome.hpp"
#include "domain/safe_integer.hpp"
#include "domain/validation_error.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "pg/values.hpp"

namespace gn::outcome {
namespace {

constexpr std::array<std::string_view, 13> PROPOSAL_COLUMNS{ "card_id", "verdict", "adopted_decision", "actual_result", "evidence", "skipped_kinds",
	"confidence", "model", "status", "decided_verdict", "decided_by", "decided_at", "created_at" };

std::string proposal_columns(std::string_view alias) {
	std::string columns;
	for (const std::string_view column : PROPOSAL_COLUMNS) {
		if (!columns.empty()) columns += ", ";
		columns += std::string(alias) + "." + std::string(column);
	}
	return columns;
}

template <std::size_t N>
std::string checked(std::string value, const std::array<std::string_view, N>& vocabulary, const char* field) {
	if (std::ranges::find(vocabulary, value) == vocabulary.end()) {
		throw domain::ValidationError(std::string("outcome proposal ") + field + " is outside the vocabulary");
	}
	return value;
}

std::string encode_evidence(const std::vector<domain::OutcomeEvidence>& evidence) {
	json::Value::Array items;
	items.reserve(evidence.size());
	for (const domain::OutcomeEvidence& item : evidence) {
		json::Value object = json::Value::object();
		object.set("kind", item.kind);
		object.set("date", item.date);
		object.set("memoriaId", item.memoria_id ? json::Value(*item.memoria_id) : json::Value());
		items.push_back(std::move(object));
	}
	return json::stringify(json::Value(std::move(items)));
}

std::string encode_strings(const std::vector<std::string>& values) {
	json::Value::Array items;
	items.reserve(values.size());
	for (const std::string& value : values) items.emplace_back(value);
	return json::stringify(json::Value(std::move(items)));
}

[[noreturn]] void throw_broken(const char* column) { throw std::runtime_error(std::string("card_outcome_proposals has invalid ") + column + " JSON"); }

json::Value parse_array(const std::string& text, const char* column) {
	json::Value value;
	try {
		value = json::parse(text);
	} catch (const json::ParseError&) {
		throw_broken(column);
	}
	if (!value.is_array()) throw_broken(column);
	return value;
}

std::vector<domain::OutcomeEvidence> decode_evidence(const std::string& text) {
	std::vector<domain::OutcomeEvidence> evidence;
	const json::Value value = parse_array(text, "evidence");
	for (const json::Value& item : value.as_array()) {
		const json::Value* kind = item.find("kind");
		const json::Value* date = item.find("date");
		const json::Value* memoria_id = item.find("memoriaId");
		const bool id_ok = memoria_id != nullptr && (memoria_id->is_null() || memoria_id->is_string());
		if (kind == nullptr || !kind->is_string() || date == nullptr || !date->is_string() || !id_ok) throw_broken("evidence");
		evidence.push_back({ .kind = kind->as_string(), .date = date->as_string(),
			.memoria_id = memoria_id->is_null() ? std::nullopt : std::optional<std::string>(memoria_id->as_string()) });
	}
	return evidence;
}

std::vector<std::string> decode_strings(const std::string& text, const char* column) {
	std::vector<std::string> values;
	const json::Value value = parse_array(text, column);
	for (const json::Value& item : value.as_array()) {
		if (!item.is_string()) throw_broken(column);
		values.push_back(item.as_string());
	}
	return values;
}

domain::OutcomeProposal map_proposal(const portus::DbRow& row) {
	std::optional<std::string> decided_verdict = pg::optional_text(row, 9, "decided_verdict");
	if (decided_verdict) decided_verdict = checked(std::move(*decided_verdict), domain::OUTCOME_VERDICTS, "decidedVerdict");
	return domain::OutcomeProposal{
		.card_id = pg::required_text(row, 0, "card_id"),
		.verdict = checked(pg::required_text(row, 1, "verdict"), domain::OUTCOME_VERDICTS, "verdict"),
		.adopted_decision = pg::required_text(row, 2, "adopted_decision"),
		.actual_result = pg::required_text(row, 3, "actual_result"),
		.evidence = decode_evidence(pg::required_text(row, 4, "evidence")),
		.skipped_kinds = decode_strings(pg::required_text(row, 5, "skipped_kinds"), "skipped_kinds"),
		.confidence = pg::required_double(row, 6, "confidence"),
		.model = pg::required_text(row, 7, "model"),
		.status = checked(pg::required_text(row, 8, "status"), domain::OUTCOME_PROPOSAL_STATUSES, "status"),
		.decided_verdict = std::move(decided_verdict),
		.decided_by = pg::optional_text(row, 10, "decided_by"),
		.decided_at = pg::optional_int(row, 11, "decided_at"),
		.created_at = pg::required_int(row, 12, "created_at"),
	};
}

}

PgOutcomeProposalRepository::PgOutcomeProposalRepository(pg::Session& session, clock::Clock clock)
	: session_(session), clock_(clock ? std::move(clock) : clock::Clock(clock::now_ms)) {}

std::vector<domain::CloneCard> PgOutcomeProposalRepository::list_targets(const FollowupWindow& window, std::int64_t limit) {
	if (!domain::is_positive_safe_integer(limit)) throw std::out_of_range("outcome proposal limit must be a positive integer");
	pg::Params params;
	params.integer(window.decided_from).integer(window.decided_to).integer(limit);
	const auto rows = session_.query(
		"SELECT " + cards::qualified_clone_card_columns("c") + "\n"
		"  FROM clone_cards c\n"
		" WHERE " + cards::active_card_clause("c") + "\n"
		"   AND c.created_at BETWEEN $1 AND $2\n"
		"   AND NOT EXISTS (SELECT 1 FROM card_outcomes o WHERE o.card_id = c.id)\n"
		"   AND NOT EXISTS (SELECT 1 FROM card_outcome_proposals p WHERE p.card_id = c.id)\n"
		"   AND NOT EXISTS (SELECT 1 FROM card_outcome_proposal_attempts a WHERE a.card_id = c.id AND a.result = 'unknown')\n"
		" ORDER BY (SELECT COUNT(*) FROM card_outcome_proposal_attempts a WHERE a.card_id = c.id) ASC, c.created_at ASC, c.id COLLATE \"C\" ASC\n"
		" LIMIT $3",
		params.views());
	std::vector<domain::CloneCard> targets;
	targets.reserve(rows.size());
	for (const auto& row : rows) targets.push_back(cards::map_pg_clone_card_row(row));
	return targets;
}

bool PgOutcomeProposalRepository::save(const domain::OutcomeProposalDraft& draft) {
	pg::Params params;
	params.text(draft.card_id).text(draft.verdict).text(draft.adopted_decision).text(draft.actual_result).text(encode_evidence(draft.evidence))
		.text(encode_strings(draft.skipped_kinds)).real(draft.confidence).text(draft.model).integer(clock_());
	//案を作っている間に人が outcome を書くか案を決めたら、その判断を残して書かない
	const auto rows = session_.query(
		"INSERT INTO card_outcome_proposals(\n"
		"  card_id, verdict, adopted_decision, actual_result, evidence, skipped_kinds, confidence, model, status, created_at\n"
		") SELECT $1::text, $2::text, $3::text, $4::text, $5::text, $6::text, $7::double precision, $8::text, 'proposed', $9::bigint\n"
		"   WHERE NOT EXISTS (SELECT 1 FROM card_outcomes WHERE card_id = $1::text)\n"
		"ON CONFLICT(card_id) DO UPDATE SET\n"
		"  verdict = excluded.verdict, adopted_decision = excluded.adopted_decision, actual_result = excluded.actual_result,\n"
		"  evidence = excluded.evidence, skipped_kinds = excluded.skipped_kinds, confidence = excluded.confidence,\n"
		"  model = excluded.model, status = 'proposed', decided_verdict = NULL, decided_by = NULL, decided_at = NULL,\n"
		"  created_at = excluded.created_at\n"
		" WHERE card_outcome_proposals.decided_verdict IS NULL\n"
		"RETURNING card_id",
		params.views());
	return rows.size() == 1;
}

void PgOutcomeProposalRepository::record_attempt(const OutcomeProposalAttempt& attempt) {
	pg::Params params;
	params.text(attempt.card_id).text(attempt.result).text(attempt.error_type).text(encode_strings(attempt.skipped_kinds)).integer(attempt.started_at)
		.integer(clock_());
	session_.execute(
		"INSERT INTO card_outcome_proposal_attempts(card_id, result, error_type, skipped_kinds, started_at, finished_at)\n"
		"VALUES ($1, $2, $3, $4, $5, $6)",
		params.views());
}

std::optional<domain::OutcomeProposal> PgOutcomeProposalRepository::get(const std::string& card_id) {
	const auto rows = session_.query("SELECT " + proposal_columns("p") + " FROM card_outcome_proposals p WHERE p.card_id = $1", { card_id });
	if (rows.empty()) return std::nullopt;
	return map_proposal(rows[0]);
}

std::optional<domain::OutcomeProposal> PgOutcomeProposalRepository::get_for_update(const std::string& card_id) {
	const auto rows = session_.query("SELECT " + proposal_columns("p") + " FROM card_outcome_proposals p WHERE p.card_id = $1 FOR UPDATE", { card_id });
	if (rows.empty()) return std::nullopt;
	return map_proposal(rows[0]);
}

std::vector<domain::OutcomeProposal> PgOutcomeProposalRepository::list(const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset) {
	pg::Params params;
	params.text(status).integer(limit).integer(offset);
	const auto rows = session_.query(
		"SELECT " + proposal_columns("p") + "\n"
		"  FROM card_outcome_proposals p\n"
		"  JOIN clone_cards c ON c.id = p.card_id\n"
		" WHERE " + cards::not_discarded_condition("c") + "\n"
		"   AND ($1::text IS NULL OR p.status = $1::text)\n"
		" ORDER BY p.created_at ASC, p.card_id COLLATE \"C\" ASC\n"
		" LIMIT $2 OFFSET $3",
		params.views());
	std::vector<domain::OutcomeProposal> proposals;
	proposals.reserve(rows.size());
	for (const auto& row : rows) proposals.push_back(map_proposal(row));
	return proposals;
}

void PgOutcomeProposalRepository::mark_decided(
	const std::string& card_id, const std::string& status, const std::optional<std::string>& decided_verdict, const std::string& decided_by) {
	pg::Params params;
	params.text(status).text(decided_verdict).text(decided_by).integer(clock_()).text(card_id);
	const auto rows = session_.query(
		"UPDATE card_outcome_proposals\n"
		"   SET status = $1, decided_verdict = $2, decided_by = $3, decided_at = $4\n"
		" WHERE card_id = $5 AND status = 'proposed'\n"
		"RETURNING card_id",
		params.views());
	if (rows.size() != 1) throw std::runtime_error("Outcome proposal for " + card_id + " is no longer pending");
}

domain::OutcomeProposalStats PgOutcomeProposalRepository::stats() {
	const auto rows = session_.query(
		"SELECT COUNT(*) FILTER (WHERE p.status = 'proposed') AS proposed,\n"
		"       COUNT(*) FILTER (WHERE p.decided_verdict = p.verdict) AS confirmed,\n"
		"       COUNT(*) FILTER (WHERE p.decided_verdict <> p.verdict) AS corrected,\n"
		"       COUNT(*) FILTER (WHERE p.status = 'rejected' AND p.decided_verdict IS NULL) AS rejected,\n"
		"       (SELECT COUNT(DISTINCT a.card_id)\n"
		"          FROM card_outcome_proposal_attempts a\n"
		"          JOIN clone_cards u ON u.id = a.card_id\n"
		"         WHERE a.result = 'unknown' AND " + cards::not_discarded_condition("u") + "\n"
		"           AND NOT EXISTS (SELECT 1 FROM card_outcome_proposals q WHERE q.card_id = a.card_id)) AS unknown\n"
		"  FROM card_outcome_proposals p\n"
		"  JOIN clone_cards c ON c.id = p.card_id\n"
		" WHERE " + cards::not_discarded_condition("c"));
	const portus::DbRow& row = rows.at(0);
	return domain::OutcomeProposalStats{
		.proposed = pg::required_int(row, 0, "proposed"),
		.confirmed = pg::required_int(row, 1, "confirmed"),
		.corrected = pg::required_int(row, 2, "corrected"),
		.rejected = pg::required_int(row, 3, "rejected"),
		.unknown = pg::required_int(row, 4, "unknown"),
	};
}

}
