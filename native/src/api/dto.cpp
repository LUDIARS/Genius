// Domain: http-api
//@spec HTTP API (port 4230, Hono)
#include "api/dto.hpp"

#include <utility>

namespace gn::api {
namespace {

using json::Value;

Value nullable(const std::optional<double>& value) { return value ? Value(*value) : Value(); }

void set_tally(Value& out, const outcome::OutcomeTally& tally) {
	out.set("total", to_json(tally.total));
	out.set("match", to_json(tally.match));
	out.set("mismatch", to_json(tally.mismatch));
	out.set("matchRate", nullable(tally.match_rate));
}

}

Value to_json(std::int64_t value) { return Value(static_cast<double>(value)); }
Value to_json(const std::optional<std::int64_t>& value) { return value ? to_json(*value) : Value(); }
Value to_json(const std::optional<std::string>& value) { return value ? Value(*value) : Value(); }

Value to_json(const std::vector<std::string>& values) {
	Value::Array out;
	out.reserve(values.size());
	for (const std::string& value : values) out.emplace_back(value);
	return Value(std::move(out));
}

Value to_json(const domain::CloneCard& card) {
	Value out = Value::object();
	out.set("id", card.id);
	out.set("domain", card.domain);
	out.set("visibility", card.visibility);
	out.set("category", to_json(card.category));
	out.set("situation", card.situation);
	out.set("judgment", card.judgment);
	out.set("rationale", card.rationale);
	out.set("tags", to_json(card.tags));
	out.set("sourceRef", card.source_ref);
	out.set("sourceTier", card.source_tier);
	out.set("confidence", card.confidence);
	out.set("decidedBy", to_json(card.decided_by));
	out.set("supersededBy", to_json(card.superseded_by));
	out.set("retiredAt", to_json(card.retired_at));
	out.set("discardedAt", to_json(card.discarded_at));
	out.set("discardReason", to_json(card.discard_reason));
	out.set("createdAt", to_json(card.created_at));
	out.set("updatedAt", to_json(card.updated_at));
	return out;
}

Value to_json(const query::QueryResult& result) {
	Value::Array cards;
	cards.reserve(result.cards.size());
	for (const domain::ScoredCloneCard& card : result.cards) {
		Value item = to_json(static_cast<const domain::CloneCard&>(card));
		item.set("score", card.score);
		cards.push_back(std::move(item));
	}
	Value out = Value::object();
	out.set("cards", Value(std::move(cards)));
	out.set("tookMs", result.took_ms);
	return out;
}

Value to_json(const domain::CardCategory& category) {
	Value out = Value::object();
	out.set("name", category.name);
	out.set("description", category.description);
	out.set("createdAt", to_json(category.created_at));
	return out;
}

Value to_json(const domain::CardFeedbackSummary& summary) {
	Value out = Value::object();
	out.set("great", to_json(summary.great));
	out.set("good", to_json(summary.good));
	out.set("poor", to_json(summary.poor));
	out.set("notInCase", to_json(summary.not_in_case));
	return out;
}

Value to_json(const domain::CardFeedbackEntry& entry) {
	Value out = Value::object();
	out.set("id", entry.id);
	out.set("cardId", entry.card_id);
	out.set("rating", entry.rating);
	out.set("queryId", to_json(entry.query_id));
	out.set("source", to_json(entry.source));
	out.set("note", to_json(entry.note));
	out.set("createdAt", to_json(entry.created_at));
	return out;
}

Value to_json(const domain::CardOutcome& outcome) {
	Value out = Value::object();
	out.set("cardId", outcome.card_id);
	out.set("adoptedDecision", outcome.adopted_decision);
	out.set("actualResult", outcome.actual_result);
	out.set("verdict", outcome.verdict);
	out.set("recordedBy", outcome.recorded_by);
	out.set("recordedVia", outcome.recorded_via);
	out.set("recordedAt", to_json(outcome.recorded_at));
	return out;
}

Value to_json(const outcome::OutcomeStats& stats) {
	Value out = Value::object();
	out.set("seat", to_json(stats.seat));
	out.set("from", to_json(stats.from));
	out.set("to", to_json(stats.to));
	set_tally(out, stats);
	Value::Array by_seat;
	for (const outcome::OutcomeSeatTally& tally : stats.by_seat) {
		Value item = Value::object();
		item.set("seat", to_json(tally.seat));
		set_tally(item, tally);
		by_seat.push_back(std::move(item));
	}
	out.set("bySeat", Value(std::move(by_seat)));
	return out;
}

Value to_json(const domain::SeatProposal& proposal) {
	Value out = Value::object();
	out.set("cardId", proposal.card_id);
	out.set("proposedSeat", to_json(proposal.proposed_seat));
	out.set("confidence", proposal.confidence);
	out.set("status", proposal.status);
	out.set("decidedSeat", to_json(proposal.decided_seat));
	out.set("decidedBy", to_json(proposal.decided_by));
	out.set("decidedAt", to_json(proposal.decided_at));
	out.set("createdAt", to_json(proposal.created_at));
	return out;
}

Value to_json(const seats::SeatCoverage& coverage) {
	Value out = Value::object();
	out.set("activeCards", to_json(coverage.active_cards));
	out.set("seated", to_json(coverage.seated));
	out.set("confirmedNoSeat", to_json(coverage.confirmed_no_seat));
	out.set("pendingProposals", to_json(coverage.pending_proposals));
	return out;
}

Value to_json(const stats::CloneStats& stats) {
	Value quadrants = Value::object();
	for (std::size_t i = 0; i < stats.quadrants.size(); ++i) quadrants.set(stats::QUADRANT_NAMES[i], to_json(stats.quadrants[i]));
	Value tiers = Value::object();
	tiers.set("1", to_json(stats.tier1));
	tiers.set("2", to_json(stats.tier2));
	Value out = Value::object();
	out.set("quadrants", std::move(quadrants));
	out.set("tiers", std::move(tiers));
	out.set("lastIngestAt", to_json(stats.last_ingest_at));
	out.set("superseded", to_json(stats.superseded));
	out.set("retired", to_json(stats.retired));
	out.set("discarded", to_json(stats.discarded));
	out.set("active", to_json(stats.active));
	out.set("total", to_json(stats.total));
	out.set("unresolvedIngestFailures", to_json(stats.unresolved_ingest_failures));
	return out;
}

Value to_json(const stats::PublicExportCard& card) {
	Value out = Value::object();
	out.set("id", card.id);
	out.set("domain", card.domain);
	out.set("visibility", "public");
	out.set("category", to_json(card.category));
	out.set("situation", card.situation);
	out.set("judgment", card.judgment);
	out.set("rationale", card.rationale);
	out.set("tags", to_json(card.tags));
	out.set("sourceTier", card.source_tier);
	out.set("confidence", card.confidence);
	out.set("createdAt", to_json(card.created_at));
	out.set("updatedAt", to_json(card.updated_at));
	return out;
}

Value to_json(const ingest::IngestRunRecord& run) {
	Value elegantia;
	if (run.elegantia) {
		elegantia = Value::object();
		elegantia.set("registered", to_json(run.elegantia->registered));
		elegantia.set("failed", to_json(run.elegantia->failed));
	}
	Value out = Value::object();
	out.set("id", run.id);
	out.set("sources", to_json(run.sources));
	out.set("status", run.status);
	out.set("filesProcessed", to_json(run.totals.files_processed));
	out.set("cardsCreated", to_json(run.totals.cards_created));
	out.set("cardsMerged", to_json(run.totals.cards_merged));
	out.set("skipped", to_json(run.totals.skipped));
	out.set("failedDocuments", to_json(run.failed_documents));
	out.set("elegantia", std::move(elegantia));
	out.set("startedAt", to_json(run.started_at));
	out.set("finishedAt", to_json(run.finished_at));
	out.set("error", to_json(run.error));
	return out;
}

Value to_json(const questions::QuestionAnswerRecord& answer) {
	Value out = Value::object();
	out.set("id", answer.id);
	out.set("questionId", answer.question_id);
	out.set("text", answer.text);
	out.set("answeredVia", answer.answered_via);
	out.set("answeredBy", to_json(answer.answered_by));
	out.set("cardId", to_json(answer.card_id));
	out.set("createdAt", to_json(answer.created_at));
	return out;
}

Value to_json(const questions::QuestionQueueEntry& question) {
	Value out = Value::object();
	out.set("id", question.id);
	out.set("question", question.question);
	out.set("context", question.context);
	out.set("category", question.category);
	out.set("domain", question.domain);
	out.set("visibility", question.visibility);
	out.set("gapKind", question.gap_kind);
	out.set("status", question.status);
	out.set("askedAt", to_json(question.asked_at));
	out.set("answeredAt", to_json(question.answered_at));
	out.set("discordMessageId", to_json(question.discord_message_id));
	out.set("createdAt", to_json(question.created_at));
	out.set("discardedAt", to_json(question.discarded_at));
	out.set("discardReason", to_json(question.discard_reason));
	Value::Array targets;
	for (const questions::QuestionTarget& target : question.targets) {
		Value item = Value::object();
		item.set("kind", target.kind);
		item.set("id", target.id);
		targets.push_back(std::move(item));
	}
	out.set("targets", Value(std::move(targets)));
	out.set("answers", list_json(question.answers));
	Value pair;
	if (question.pair_card_ids) {
		Value::Array ids;
		ids.emplace_back(question.pair_card_ids->first);
		ids.emplace_back(question.pair_card_ids->second);
		pair = Value(std::move(ids));
	}
	out.set("pairCardIds", std::move(pair));
	return out;
}

Value to_json(const questions::AnswerQuestionResult& result) {
	Value out = Value::object();
	out.set("question", to_json(result.question));
	out.set("answer", to_json(result.answer));
	out.set("card", to_json(result.card));
	out.set("supersededCardId", to_json(result.superseded_card_id));
	return out;
}

Value to_json(const services::ReadinessStatus& status) {
	Value out = Value::object();
	out.set("ok", status.ok);
	out.set("model", status.model);
	out.set("cards", to_json(status.cards));
	out.set("ollama", status.ollama);
	out.set("buildStale", status.build_stale);
	return out;
}

Value to_json(const domain::OutcomeProposal& proposal) {
	Value::Array evidence;
	for (const domain::OutcomeEvidence& item : proposal.evidence) {
		Value value = Value::object();
		value.set("kind", item.kind);
		value.set("date", item.date);
		value.set("memoriaId", to_json(item.memoria_id));
		evidence.push_back(std::move(value));
	}
	Value::Array summary;
	for (const domain::OutcomeEvidenceSummary& item : domain::summarize_outcome_evidence(proposal.evidence)) {
		Value value = Value::object();
		value.set("kind", item.kind);
		value.set("count", to_json(item.count));
		value.set("firstDate", item.first_date);
		value.set("lastDate", item.last_date);
		summary.push_back(std::move(value));
	}
	Value out = Value::object();
	out.set("cardId", proposal.card_id);
	out.set("verdict", proposal.verdict);
	out.set("confidence", proposal.confidence);
	out.set("adoptedDecision", proposal.adopted_decision);
	out.set("actualResult", proposal.actual_result);
	out.set("evidenceSummary", Value(std::move(summary)));
	out.set("evidence", Value(std::move(evidence)));
	out.set("skippedKinds", to_json(proposal.skipped_kinds));
	out.set("model", proposal.model);
	out.set("status", proposal.status);
	out.set("decidedVerdict", to_json(proposal.decided_verdict));
	out.set("decidedBy", to_json(proposal.decided_by));
	out.set("decidedAt", to_json(proposal.decided_at));
	out.set("createdAt", to_json(proposal.created_at));
	return out;
}

Value to_json(const domain::OutcomeProposalStats& stats) {
	Value out = Value::object();
	out.set("proposed", to_json(stats.proposed));
	out.set("confirmed", to_json(stats.confirmed));
	out.set("corrected", to_json(stats.corrected));
	out.set("rejected", to_json(stats.rejected));
	out.set("unknown", to_json(stats.unknown));
	return out;
}

}
