// Domain: http-api
#pragma once
//id で答えの決まる偽の services (native/tests/tools/api-compat.ts と同じ答え)。受けた入力を calls に残す
//  id "missing" は無い、"discarded" は捨てたカード、"conflict" は断られる操作、"broken" は想定外の例外、それ以外は 1 件返す
#include <stdexcept>
#include <string>
#include <vector>

#include "api/dto.hpp"
#include "api/services.hpp"
#include "cards/card_discarded_error.hpp"
#include "cards/card_not_found_error.hpp"
#include "categories/category_repository.hpp"
#include "feedback/card_feedback_not_allowed_error.hpp"
#include "ingest/ingest_options.hpp"
#include "outcome/outcome_proposal_error.hpp"
#include "questions/question_errors.hpp"
#include "seats/seat_decision_conflict_error.hpp"
#include "services/card_promotion_rejected_error.hpp"

namespace gn::test {

struct FakeApi {
	json::Value::Array calls;
	bool ready = true;

	void call(const char* op, json::Value input) {
		json::Value entry = json::Value::object();
		entry.set("op", op);
		entry.set("input", std::move(input));
		calls.push_back(std::move(entry));
	}
	api::ApiServices services();
};

namespace fake {

using json::Value;

inline void failing(const std::string& id) {
	if (id == "broken") throw std::runtime_error("database is locked: secret detail");
}
inline void require_existing(const std::string& id) {
	failing(id);
	if (id == "missing") throw cards::CardNotFoundError(id);
}
inline void require_open_card(const std::string& id) {
	require_existing(id);
	if (id == "discarded") throw cards::CardDiscardedError(id);
}

//"full" は全部の項目に値があり、ほかは null を取れる項目が null
inline domain::CloneCard card_of(const std::string& id) {
	domain::CloneCard card;
	card.id = id;
	card.domain = "work";
	card.visibility = "public";
	card.situation = "situation";
	card.judgment = "judgment";
	card.rationale = "rationale";
	card.source_ref = "manual:" + id;
	card.confidence = 1;
	card.created_at = 1700000000000;
	card.updated_at = 1700000000003;
	if (id != "full") return card;
	card.visibility = "sensitive";
	card.category = "tech";
	card.situation = "状況 \"引用\" \\ と\n改行 \u2028 \x01 😀";
	card.tags.emplace_back("a");
	card.tags.emplace_back("タグ");
	card.source_tier = 2;
	card.confidence = 0.1;
	card.decided_by = "km";
	card.superseded_by = "next";
	card.retired_at = 1700000000001;
	card.discarded_at = 1700000000002;
	card.discard_reason = "ended-session";
	return card;
}

inline domain::CardFeedbackSummary summary_of() { return { .great = 1, .good = 2, .poor = 3, .not_in_case = 4 }; }

inline domain::CardOutcome outcome_of(const std::string& card_id) {
	return { .card_id = card_id, .adopted_decision = "採用した", .actual_result = "結果", .verdict = "match", .recorded_by = "km",
		.recorded_via = "ui", .recorded_at = 1700000000004 };
}

inline domain::CardFeedbackEntry feedback_entry(const std::string& id, const std::string& card_id, const std::string& rating, std::int64_t created_at) {
	return { .id = id, .card_id = card_id, .rating = rating, .query_id = {}, .source = {}, .note = {}, .created_at = created_at };
}

inline questions::QuestionQueueEntry question_of(const std::string& id) {
	questions::QuestionQueueEntry entry;
	entry.id = id;
	entry.question = "どちら?";
	entry.context = "文脈";
	entry.category = "general";
	entry.domain = "work";
	entry.visibility = "public";
	entry.gap_kind = "low-confidence";
	entry.status = "open";
	entry.created_at = 4;
	entry.targets.push_back({ .kind = "card", .id = "c1" });
	if (id != "full") return entry;
	entry.gap_kind = "contradiction";
	entry.status = "answered";
	entry.asked_at = 5;
	entry.answered_at = 6;
	entry.discord_message_id = "m1";
	entry.discarded_at = 7;
	entry.discard_reason = "ended-session";
	entry.answers.push_back({ .id = "a1", .question_id = id, .text = "答え", .answered_via = "ui", .answered_by = {}, .card_id = "c2", .created_at = 6 });
	entry.pair_card_ids.emplace("c1", "c2");
	return entry;
}

inline void question_failure(const std::string& id) {
	failing(id);
	if (id == "missing") throw questions::QuestionNotFoundError(id);
	if (id == "conflict") throw questions::QuestionNotOpenError(id, "dismissed");
	if (id == "discarded") throw questions::QuestionDiscardedError(id, "ended-session");
	if (id == "pending") throw questions::QuestionAnswerPendingError(id);
	if (id == "winner") throw questions::ContradictionWinnerRequiredError(id);
	if (id == "mismatch") throw questions::ContradictionWinnerMismatchError(id, "c9");
}

inline ingest::IngestRunRecord run_of(const std::string& id) {
	ingest::IngestRunRecord run;
	run.id = id;
	run.sources.emplace_back("memory");
	run.sources.emplace_back("review");
	run.status = "completed";
	run.totals = { .files_processed = 1, .cards_created = 2, .cards_merged = 3, .skipped = 4 };
	run.failed_documents = 5;
	run.started_at = 10;
	if (id != "full") return run;
	run.status = "failed";
	run.elegantia = ingest::IngestElegantiaStats{ .registered = 1, .failed = 2 };
	run.finished_at = 11;
	run.error = "止まった";
	return run;
}

inline domain::SeatProposal seat_of(const std::string& card_id, bool decided) {
	domain::SeatProposal seat;
	seat.card_id = card_id;
	seat.confidence = 0.5;
	seat.status = decided ? "confirmed" : "proposed";
	seat.created_at = 7;
	if (!decided) return seat;
	seat.proposed_seat = "pm";
	seat.decided_seat = "po";
	seat.decided_by = "km";
	seat.decided_at = 8;
	return seat;
}

inline domain::OutcomeProposal proposal_of(const std::string& card_id) {
	domain::OutcomeProposal proposal;
	proposal.card_id = card_id;
	proposal.verdict = "match";
	proposal.adopted_decision = "採用した";
	proposal.actual_result = "結果";
	proposal.evidence.push_back({ .kind = "git_commit", .date = "2026-12-02", .memoria_id = "42" });
	proposal.evidence.push_back({ .kind = "git_commit", .date = "2026-12-05", .memoria_id = "43" });
	proposal.evidence.push_back({ .kind = "work_time", .date = "2026-12-03", .memoria_id = {} });
	proposal.skipped_kinds.emplace_back("sleep");
	proposal.confidence = 0.8;
	proposal.model = "local";
	proposal.status = "proposed";
	proposal.created_at = 9;
	return proposal;
}

//Node 版の偽物が受ける入力と同じ形 (省略した項目は出さない)
template <class T>
void set_present(Value& out, const char* key, const std::optional<T>& value) {
	if (value) out.set(key, Value(*value));
}
inline void set_present(Value& out, const char* key, const std::optional<std::int64_t>& value) {
	if (value) out.set(key, api::to_json(*value));
}
inline void set_present(Value& out, const char* key, const std::optional<std::vector<std::string>>& value) {
	if (value) out.set(key, api::to_json(*value));
}
inline void set_present(Value& out, const char* key, const std::optional<std::optional<std::string>>& value) {
	if (value) out.set(key, api::to_json(*value));
}

}

inline api::ApiServices FakeApi::services() {
	using fake::failing;
	using fake::require_existing;
	using fake::require_open_card;
	using fake::card_of;
	using fake::summary_of;
	using fake::outcome_of;
	using fake::feedback_entry;
	using fake::question_of;
	using fake::question_failure;
	using fake::run_of;
	using fake::seat_of;
	using fake::proposal_of;
	using fake::set_present;
	using api::to_json;
	using json::Value;
	api::ApiServices out;
	out.health.ready = [this] {
		return services::ReadinessStatus{ .ok = ready, .model = "bge-m3", .cards = 12, .ollama = ready, .build_stale = false };
	};
	out.query.query_many = [this](const std::vector<query::QueryInput>& inputs) {
		Value::Array items;
		std::vector<query::QueryResult> results;
		for (const query::QueryInput& input : inputs) {
			Value item = Value::object();
			item.set("text", input.text);
			set_present(item, "domain", input.domain);
			set_present(item, "visibility", input.visibility);
			set_present(item, "categories", input.categories);
			item.set("k", to_json(input.k));
			items.push_back(std::move(item));
			domain::ScoredCloneCard card;
			static_cast<domain::CloneCard&>(card) = card_of("full");
			card.score = 0.123456789;
			query::QueryResult result;
			result.cards.push_back(std::move(card));
			result.took_ms = 2;
			results.push_back(std::move(result));
		}
		call("query", Value(std::move(items)));
		return results;
	};
	out.cards.list = [this](const cards::CardListFilters& filters) {
		Value input = Value::object();
		set_present(input, "domain", filters.domain);
		set_present(input, "visibility", filters.visibility);
		set_present(input, "category", filters.category);
		set_present(input, "tag", filters.tag);
		set_present(input, "q", filters.query);
		input.set("limit", to_json(filters.limit));
		input.set("offset", to_json(filters.offset));
		input.set("includeSuperseded", filters.include_superseded);
		input.set("includeRetired", filters.include_retired);
		input.set("includeDiscarded", filters.include_discarded);
		input.set("sort", filters.sort);
		input.set("order", filters.order);
		call("cards.list", std::move(input));
		std::vector<domain::CloneCard> cards;
		cards.push_back(card_of("plain"));
		cards.push_back(card_of("full"));
		return cards;
	};
	out.cards.get = [](const std::string& id) -> std::optional<domain::CloneCard> {
		failing(id);
		if (id == "missing") return std::nullopt;
		return card_of(id);
	};
	out.cards.create = [this](const services::ManualCardInput& card) {
		Value input = Value::object();
		input.set("domain", card.domain);
		input.set("visibility", card.visibility);
		input.set("category", to_json(card.category));
		input.set("situation", card.situation);
		input.set("judgment", card.judgment);
		input.set("rationale", card.rationale);
		input.set("tags", to_json(card.tags));
		input.set("confidence", card.confidence);
		set_present(input, "sourceRef", card.source_ref);
		input.set("sourceTier", card.source_tier.value_or(1));
		call("cards.create", std::move(input));
		return card_of("plain");
	};
	out.cards.patch = [this](const std::string& id, const domain::CardPatch& patch, const std::string& changed_by) -> std::optional<domain::CloneCard> {
		Value fields = Value::object();
		set_present(fields, "domain", patch.domain);
		set_present(fields, "visibility", patch.visibility);
		set_present(fields, "category", patch.category);
		set_present(fields, "situation", patch.situation);
		set_present(fields, "judgment", patch.judgment);
		set_present(fields, "rationale", patch.rationale);
		set_present(fields, "tags", patch.tags);
		set_present(fields, "confidence", patch.confidence);
		set_present(fields, "supersededBy", patch.superseded_by);
		set_present(fields, "retired", patch.retired);
		Value input = Value::object();
		input.set("id", id);
		input.set("patch", std::move(fields));
		input.set("changedBy", changed_by);
		call("cards.patch", std::move(input));
		failing(id);
		if (id == "conflict") throw services::CardPromotionRejectedError(id);
		if (id == "missing") return std::nullopt;
		return card_of(id);
	};
	out.cards.supersede_chain = [](const std::string& id) -> std::optional<cards::SupersedeChain> {
		if (id == "missing") return std::nullopt;
		cards::SupersedeChain chain;
		chain.card = card_of(id);
		chain.supersedes.push_back(card_of("old"));
		chain.superseded_by.push_back(card_of("new"));
		chain.superseded_by.push_back(card_of("newer"));
		return chain;
	};
	out.categories.list = [] {
		std::vector<domain::CardCategory> items;
		items.push_back({ .name = "general", .description = "そのほか", .created_at = 1 });
		return items;
	};
	out.categories.create = [this](const domain::CreateCategoryInput& input) {
		Value value = Value::object();
		value.set("name", input.name);
		value.set("description", input.description);
		call("categories.create", std::move(value));
		if (input.name == "general") throw categories::CategoryExistsError(input.name);
		return domain::CardCategory{ .name = input.name, .description = input.description, .created_at = 2 };
	};
	out.categories.find_unknown = [this](const std::vector<std::string>& names) {
		call("categories.findUnknown", to_json(names));
		std::vector<std::string> unknown;
		for (const std::string& name : names) {
			if (name.starts_with("nope")) unknown.push_back(name);
		}
		return unknown;
	};
	out.ingest.start = [this](const ingest::IngestOptions& options) {
		Value input = Value::object();
		set_present(input, "sources", options.sources);
		set_present(input, "tier2", options.tier2);
		set_present(input, "budgetFiles", options.budget_files);
		set_present(input, "allowMissing", options.allow_missing);
		set_present(input, "retryFailed", options.retry_failed);
		call("ingest.start", std::move(input));
		if (options.budget_files == 98) throw ingest::IngestSourceBusyError("Ingest source already has an active run: claude-jsonl");
		if (options.budget_files == 99) throw ingest::IngestValidationError("no source is configured");
		ingest::IngestRunRecord run = run_of("run-1");
		run.status = "running";
		return run;
	};
	out.ingest.status = [](const std::string& id) -> std::optional<ingest::IngestRunRecord> {
		if (id == "missing") return std::nullopt;
		return run_of(id);
	};
	out.ingest.unresolved_failures = [this](const std::vector<std::string>& sources) -> std::int64_t {
		call("ingest.unresolvedFailures", to_json(sources));
		return 3;
	};
	out.stats.get = [] {
		stats::CloneStats value;
		value.quadrants = { 1, 2, 3, 4 };
		value.tier1 = 5;
		value.tier2 = 5;
		value.superseded = 1;
		value.retired = 2;
		value.discarded = 3;
		value.active = 4;
		value.total = 10;
		value.unresolved_ingest_failures = 7;
		return value;
	};
	out.stats.export_public = [this](const std::optional<std::string>& category) {
		Value input = Value::object();
		set_present(input, "category", category);
		call("stats.exportPublic", std::move(input));
		const domain::CloneCard card = card_of("plain");
		stats::PublicExportCard item;
		item.id = card.id;
		item.domain = card.domain;
		item.situation = card.situation;
		item.judgment = card.judgment;
		item.rationale = card.rationale;
		item.confidence = card.confidence;
		item.created_at = card.created_at;
		item.updated_at = card.updated_at;
		std::vector<stats::PublicExportCard> items;
		items.push_back(std::move(item));
		return items;
	};
	out.feedback.record = [this](const std::string& card_id, const domain::RecordCardFeedbackInput& feedback, bool public_only) {
		Value fields = Value::object();
		fields.set("rating", feedback.rating);
		set_present(fields, "queryId", feedback.query_id);
		set_present(fields, "source", feedback.source);
		set_present(fields, "note", feedback.note);
		Value options = Value::object();
		options.set("publicOnly", public_only);
		Value input = Value::object();
		input.set("cardId", card_id);
		input.set("input", std::move(fields));
		input.set("options", std::move(options));
		call("feedback.record", std::move(input));
		require_open_card(card_id);
		if (card_id == "conflict") throw feedback::CardFeedbackNotAllowedError(card_id);
		return feedback::RecordFeedbackResult{ .entry = feedback_entry("f1", card_id, feedback.rating, 1), .summary = summary_of(), .archived = true };
	};
	out.feedback.view = [this](const std::string& card_id, std::int64_t limit) {
		require_existing(card_id);
		Value input = Value::object();
		input.set("cardId", card_id);
		input.set("limit", to_json(limit));
		call("feedback.recent", std::move(input));
		api::CardFeedbackView view;
		if (card_id != "plain") view.summary = summary_of();
		domain::CardFeedbackEntry noted = feedback_entry("f2", card_id, "not-in-case", 2);
		noted.query_id = "q";
		noted.source = "s";
		noted.note = "覚え書き";
		view.recent.push_back(std::move(noted));
		view.recent.push_back(feedback_entry("f1", card_id, "great", 1));
		return view;
	};
	out.feedback.summaries = [](const std::vector<std::string>& ids) {
		std::map<std::string, domain::CardFeedbackSummary> found;
		for (const std::string& id : ids) {
			if (id != "plain") found.emplace(id, summary_of());
		}
		return found;
	};
	out.outcome.record = [this](const std::string& card_id, const domain::RecordOutcomeInput& outcome, const std::string& via) {
		Value fields = Value::object();
		fields.set("adoptedDecision", outcome.adopted_decision);
		fields.set("actualResult", outcome.actual_result);
		fields.set("verdict", outcome.verdict);
		fields.set("recordedBy", outcome.recorded_by);
		Value input = Value::object();
		input.set("cardId", card_id);
		input.set("input", std::move(fields));
		input.set("via", via);
		call("outcome.record", std::move(input));
		require_open_card(card_id);
		return outcome_of(card_id);
	};
	out.outcome.get = [](const std::string& card_id) -> std::optional<domain::CardOutcome> {
		require_existing(card_id);
		if (card_id == "plain") return std::nullopt;
		return outcome_of(card_id);
	};
	out.outcome.get_many = [](const std::vector<std::string>& ids) {
		std::map<std::string, domain::CardOutcome> found;
		for (const std::string& id : ids) {
			if (id != "plain") found.emplace(id, outcome_of(id));
		}
		return found;
	};
	out.outcome.stats = [this](const outcome::OutcomeStatsQuery& query) {
		Value input = Value::object();
		input.set("seat", to_json(query.seat));
		input.set("from", to_json(query.from));
		input.set("to", to_json(query.to));
		call("outcome.stats", std::move(input));
		if (query.from && query.to && *query.from > *query.to) throw std::out_of_range("from must not be after to");
		const auto tally = [](outcome::OutcomeTally& item, std::int64_t total, std::optional<double> rate) {
			item.total = total;
			item.match = 1;
			item.mismatch = 2;
			item.match_rate = rate;
		};
		outcome::OutcomeStats stats;
		stats.seat = query.seat;
		stats.from = query.from;
		stats.to = query.to;
		tally(stats, 3, 1.0 / 3);
		outcome::OutcomeSeatTally seated;
		seated.seat = "pm";
		tally(seated, 3, 1.0 / 3);
		outcome::OutcomeSeatTally unseated;
		tally(unseated, 0, std::nullopt);
		stats.by_seat.push_back(std::move(seated));
		stats.by_seat.push_back(std::move(unseated));
		return stats;
	};
	out.outcome_proposals.list = [this](const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset) {
		Value input = Value::object();
		input.set("status", to_json(status));
		input.set("limit", to_json(limit));
		input.set("offset", to_json(offset));
		call("outcomeProposals.list", std::move(input));
		std::vector<domain::OutcomeProposal> items;
		items.push_back(proposal_of("plain"));
		return items;
	};
	out.outcome_proposals.decide = [this](const std::string& card_id, const domain::OutcomeProposalDecision& decision) {
		Value input = Value::object();
		input.set("cardId", card_id);
		input.set("action", decision.action);
		input.set("by", decision.by);
		input.set("via", decision.via);
		set_present(input, "verdict", decision.verdict);
		set_present(input, "adoptedDecision", decision.adopted_decision);
		set_present(input, "actualResult", decision.actual_result);
		call("outcomeProposals.decide", std::move(input));
		require_open_card(card_id);
		if (card_id == "conflict") throw outcome::OutcomeProposalConflictError("already decided: " + card_id);
		outcome::OutcomeProposalDecisionResult result;
		result.proposal = proposal_of(card_id);
		result.proposal.status = decision.action == "confirm" ? "confirmed" : "rejected";
		if (decision.action != "reject") result.outcome = outcome_of(card_id);
		return result;
	};
	out.outcome_proposals.stats = [] {
		return domain::OutcomeProposalStats{ .proposed = 1, .confirmed = 2, .corrected = 3, .rejected = 4, .unknown = 5 };
	};
	out.seats.generate = [this](std::int64_t limit) {
		call("seats.generate", to_json(limit));
		return seats::GenerateSeatProposalsResult{ .scanned = 3, .proposed = 2, .failed = 1 };
	};
	out.seats.list = [this](const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset) {
		Value input = Value::object();
		input.set("status", to_json(status));
		input.set("limit", to_json(limit));
		input.set("offset", to_json(offset));
		call("seats.list", std::move(input));
		std::vector<domain::SeatProposal> items;
		items.push_back(seat_of("plain", false));
		items.push_back(seat_of("full", true));
		return items;
	};
	out.seats.decide = [this](const std::string& card_id, const domain::SeatDecision& decision) {
		Value fields = Value::object();
		fields.set("action", decision.action);
		set_present(fields, "seat", decision.seat);
		fields.set("decidedBy", decision.decided_by);
		Value input = Value::object();
		input.set("cardId", card_id);
		input.set("decision", std::move(fields));
		call("seats.decide", std::move(input));
		require_open_card(card_id);
		if (card_id == "conflict") throw seats::SeatDecisionConflictError("Seat proposal is already confirmed: " + card_id);
		return seat_of(card_id, true);
	};
	out.seats.coverage = [] { return seats::SeatCoverage{ .active_cards = 9, .seated = 1, .confirmed_no_seat = 2, .pending_proposals = 3 }; };
	out.seats.seats_of = [](const std::vector<std::string>& ids) {
		std::map<std::string, std::string> found;
		for (const std::string& id : ids) {
			if (id != "plain") found.emplace(id, "pm");
		}
		return found;
	};
	out.questions.list = [this](const questions::ListQuestionsInput& query) {
		Value input = Value::object();
		set_present(input, "status", query.status);
		input.set("limit", to_json(query.limit));
		input.set("offset", to_json(query.offset));
		call("questions.list", std::move(input));
		std::vector<questions::QuestionQueueEntry> items;
		items.push_back(question_of("plain"));
		items.push_back(question_of("full"));
		return items;
	};
	out.questions.get = [](const std::string& id) -> std::optional<questions::QuestionQueueEntry> {
		if (id == "missing") return std::nullopt;
		return question_of(id);
	};
	out.questions.answer = [this](const questions::AnswerQuestionInput& answer) {
		Value input = Value::object();
		input.set("questionId", answer.question_id);
		input.set("text", answer.text);
		input.set("answeredVia", answer.answered_via);
		set_present(input, "winnerCardId", answer.winner_card_id);
		call("questions.answer", std::move(input));
		question_failure(answer.question_id);
		questions::AnswerQuestionResult result;
		result.question = question_of("full");
		result.answer = result.question.answers.at(0);
		result.card = card_of("plain");
		return result;
	};
	out.questions.dismiss = [this](const std::string& id) {
		call("questions.dismiss", Value(id));
		question_failure(id);
		questions::QuestionQueueEntry entry = question_of("plain");
		entry.status = "dismissed";
		return entry;
	};
	return out;
}

}
