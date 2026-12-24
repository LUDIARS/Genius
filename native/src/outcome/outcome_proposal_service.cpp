// Domain: judgment-outcome
#include "outcome/outcome_proposal_service.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "cards/card_not_found_error.hpp"
#include "domain/validation_error.hpp"
#include "outcome/outcome_proposal_error.hpp"
#include "text/js_string.hpp"

namespace gn::outcome {
namespace {

template <std::size_t N>
void require_in(const std::string& value, const std::array<std::string_view, N>& vocabulary, const std::string& field) {
	if (std::ranges::find(vocabulary, value) == vocabulary.end()) throw domain::ValidationError("outcome proposal decision " + field + " is outside the vocabulary");
}

std::string required_field(const std::optional<std::string>& value, const std::string& field, std::size_t max_length) {
	std::string trimmed = value ? text::js_trim(*value) : std::string();
	if (trimmed.empty()) throw domain::ValidationError("outcome proposal decision " + field + " must not be empty");
	if (text::utf16_length(trimmed) > max_length) {
		throw domain::ValidationError("outcome proposal decision " + field + " exceeds " + std::to_string(max_length) + " characters");
	}
	return trimmed;
}

//人の書く内容。correct 以外で渡されたら、黙って捨てずに誤りにする
std::optional<domain::RecordOutcomeInput> corrected_input(const domain::OutcomeProposalDecision& decision, const std::string& by) {
	if (decision.action != "correct") {
		if (decision.verdict || decision.adopted_decision || decision.actual_result) {
			throw domain::ValidationError("outcome proposal decision " + decision.action + " takes no verdict, adoptedDecision, or actualResult");
		}
		return std::nullopt;
	}
	if (!decision.verdict) throw domain::ValidationError("outcome proposal decision verdict must not be empty");
	require_in(*decision.verdict, domain::OUTCOME_VERDICTS, "verdict");
	return domain::RecordOutcomeInput{
		.adopted_decision = required_field(decision.adopted_decision, "adoptedDecision", domain::MAX_OUTCOME_TEXT_LENGTH),
		.actual_result = required_field(decision.actual_result, "actualResult", domain::MAX_OUTCOME_TEXT_LENGTH),
		.verdict = *decision.verdict,
		.recorded_by = by,
	};
}

}

OutcomeProposalService::OutcomeProposalService(pg::Session& session, clock::Clock clock)
	: session_(session), cards_(session), outcomes_(session, clock), outcome_service_(cards_, outcomes_), proposals_(session, std::move(clock)) {}

std::optional<domain::OutcomeProposal> OutcomeProposalService::get(const std::string& card_id) { return proposals_.get(card_id); }

std::vector<domain::OutcomeProposal> OutcomeProposalService::list(const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset) {
	if (status) require_in(*status, domain::OUTCOME_PROPOSAL_STATUSES, "status");
	if (limit < 1 || offset < 0) throw std::out_of_range("outcome proposal limit must be positive and offset must not be negative");
	return proposals_.list(status, limit, offset);
}

OutcomeProposalDecisionResult OutcomeProposalService::decide(const std::string& card_id, const domain::OutcomeProposalDecision& decision) {
	require_in(decision.action, domain::OUTCOME_PROPOSAL_ACTIONS, "action");
	require_in(decision.via, domain::OUTCOME_RECORDED_VIA, "via");
	const std::string by = required_field(decision.by, "by", domain::MAX_OUTCOME_DECIDER_LENGTH);
	const std::optional<domain::RecordOutcomeInput> corrected = corrected_input(decision, by);

	return session_.transaction([&] {
		if (!cards_.get_by_id(card_id)) throw cards::CardNotFoundError(card_id);
		const auto proposal = proposals_.get_for_update(card_id);
		if (!proposal) throw OutcomeProposalConflictError("Card has no outcome proposal: " + card_id);
		if (proposal->status != "proposed") throw OutcomeProposalConflictError("Outcome proposal is already " + proposal->status + ": " + card_id);

		OutcomeProposalDecisionResult result;
		if (decision.action == "reject") {
			proposals_.mark_decided(card_id, "rejected", std::nullopt, by);
		} else {
			//案を出した後に手で書いた outcome を、案の確定で上書きしない。直すなら今までどおり outcome を書き直す
			if (outcomes_.get(card_id)) throw OutcomeProposalConflictError("Card already has an outcome: " + card_id);
			const domain::RecordOutcomeInput input = corrected.value_or(domain::RecordOutcomeInput{
				.adopted_decision = proposal->adopted_decision, .actual_result = proposal->actual_result, .verdict = proposal->verdict, .recorded_by = by });
			result.outcome = outcome_service_.record(card_id, input, decision.via);
			proposals_.mark_decided(card_id, decision.action == "confirm" ? "confirmed" : "rejected", input.verdict, by);
		}
		result.proposal = proposals_.get(card_id).value();
		return result;
	});
}

domain::OutcomeProposalStats OutcomeProposalService::stats() { return proposals_.stats(); }

}
