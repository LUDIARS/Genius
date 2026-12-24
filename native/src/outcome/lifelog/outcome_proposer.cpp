// Domain: judgment-outcome
#include "outcome/lifelog/outcome_proposer.hpp"

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>
#include <vector>

#include "cards/card_discarded_error.hpp"
#include "cards/card_not_found_error.hpp"
#include "cards/pg_card_repository.hpp"
#include "distill/distill_errors.hpp"
#include "log/exception_type_name.hpp"
#include "outcome/followup_window.hpp"
#include "outcome/lifelog/memoria_lifelog_client.hpp"
#include "outcome/lifelog/proposal_completion.hpp"
#include "outcome/outcome_proposal_error.hpp"
#include "outcome/pg_card_outcome_repository.hpp"
#include "pg/session.hpp"

namespace gn::outcome {
namespace {

constexpr std::int64_t DAY_MS = 24LL * 60 * 60 * 1'000;

//自分で組み立てた文面だけを警告に出す。ほかの例外は本文を含み得るので型の名前だけ
std::string safe_message(const std::exception_ptr& error) {
	try {
		std::rethrow_exception(error);
	} catch (const LifelogReadError& known) {
		return known.what();
	} catch (const embedding::EmbeddingError& known) {
		return known.what();
	} catch (const distill::DistillationBackendError& known) {
		return known.what();
	} catch (const distill::DistillationOutputError& known) {
		return known.what();
	} catch (...) {
		return log::exception_type_name(error);
	}
}

}

OutcomeProposer::OutcomeProposer(portus::DbPool& pool, OutcomeProposerOptions options) : pool_(pool), options_(std::move(options)) {
	if (!options_.collect || !options_.embedder || !options_.llm) throw std::invalid_argument("OutcomeProposer needs collect, an embedder and an LLM");
	if (!options_.clock) options_.clock = clock::now_ms;
	if (!options_.warning_sink) options_.warning_sink = log::stderr_warning_sink();
}

OutcomeProposerCounts OutcomeProposer::run(std::optional<std::int64_t> limit) {
	const FollowupWindow window = followup_due_window(options_.clock(), options_.delay_days, options_.window_days);
	std::vector<domain::CloneCard> targets;
	{
		pg::Session session(pool_);
		targets = PgOutcomeProposalRepository(session, options_.clock).list_targets(window, limit.value_or(options_.max_per_run));
	}
	OutcomeProposerCounts counts;
	for (const domain::CloneCard& card : targets) {
		const std::string result = attempt(card);
		(result == "proposed" ? counts.proposed : result == "unknown" ? counts.unknown : counts.failed) += 1;
	}
	return counts;
}

std::optional<domain::OutcomeProposal> OutcomeProposer::propose(const std::string& card_id) {
	std::optional<domain::CloneCard> card;
	{
		pg::Session session(pool_);
		card = cards::PgCardRepository(session).get_by_id(card_id);
		if (!card) throw cards::CardNotFoundError(card_id);
		if (card->discarded_at) throw cards::CardDiscardedError(card_id);
		if (PgCardOutcomeRepository(session).get(card_id)) throw OutcomeProposalConflictError("Card already has an outcome: " + card_id);
		const auto existing = PgOutcomeProposalRepository(session).get(card_id);
		if (existing && existing->decided_verdict) throw OutcomeProposalConflictError("Outcome proposal is already " + existing->status + ": " + card_id);
	}
	if (attempt(*card) != "proposed") return std::nullopt;
	pg::Session session(pool_);
	return PgOutcomeProposalRepository(session).get(card_id);
}

std::string OutcomeProposer::attempt(const domain::CloneCard& card) {
	OutcomeProposalAttempt record{ .card_id = card.id, .result = "failed", .started_at = options_.clock() };
	std::optional<domain::OutcomeProposalDraft> made;
	try {
		LifelogCollection collection;
		made = draft(card, collection);
		record.result = made ? "proposed" : "unknown";
		record.skipped_kinds = std::move(collection.skipped_kinds);
	} catch (const std::exception&) {
		const std::exception_ptr error = std::current_exception();
		record.error_type = log::exception_type_name(error);
		options_.warning_sink("[outcome] failed to propose an outcome for card " + card.id + ": " + safe_message(error));
	}
	pg::Session session(pool_);
	PgOutcomeProposalRepository proposals(session, options_.clock);
	session.transaction([&] {
		//作っている間に人が outcome を書いたら案は要らない。作った事実だけを残す
		if (made && !proposals.save(*made)) {
			options_.warning_sink("[outcome] dropped the proposal for card " + card.id + " because a person already recorded its outcome");
		}
		proposals.record_attempt(record);
	});
	return record.result;
}

std::optional<domain::OutcomeProposalDraft> OutcomeProposer::draft(const domain::CloneCard& card, LifelogCollection& collection) {
	const std::int64_t now = options_.clock();
	const std::int64_t end = std::max(card.created_at, std::min(now, card.created_at + options_.delay_days * DAY_MS));
	collection = options_.collect({ .from = card.created_at, .to = end }, now);
	const std::vector<LifelogEvent> evidence =
		filter_evidence(*options_.embedder, card.situation + "\n" + card.judgment, collection.events, options_.filter);
	//近い出来事が無ければ LLM を呼ばない (§4)
	if (evidence.empty()) return std::nullopt;
	std::optional<ProposalJudgment> judgment = judge_outcome(*options_.llm, card, evidence);
	if (!judgment) return std::nullopt;
	domain::OutcomeProposalDraft result{
		.card_id = card.id,
		.verdict = std::move(judgment->verdict),
		.adopted_decision = std::move(judgment->adopted_decision),
		.actual_result = std::move(judgment->actual_result),
		.evidence = {},
		.skipped_kinds = collection.skipped_kinds,
		.confidence = judgment->confidence,
		.model = options_.model,
	};
	for (const std::size_t index : judgment->evidence) {
		const LifelogEvent& event = evidence[index];
		result.evidence.push_back({ .kind = event.kind, .date = event.date, .memoria_id = event.memoria_id });
	}
	return result;
}

}
