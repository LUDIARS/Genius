// Domain: judgment-outcome
#include "seats/seat_proposal_service.hpp"

#include <stdexcept>
#include <utility>

#include "cards/card_discarded_error.hpp"
#include "cards/card_not_found_error.hpp"
#include "domain/validation_error.hpp"
#include "pg/errors.hpp"
#include "seats/seat_decision.hpp"
#include "seats/seat_decision_conflict_error.hpp"
#include "seats/seat_label.hpp"

namespace gn::seats {
namespace {

constexpr const char* INSTRUCTIONS =
	"Classify which decision-making seat a judgment card belongs to.\n"
	"A seat is the role whose question the judgment answers.\n"
	"If the card is not a decision of any listed seat, choose \"none\".";

//sensitive なカードはこのマシンの外の判定へ渡さない (categorize と同じ)
classify::Disclosure disclosure_of(const std::string& visibility) {
	return visibility == "public" ? classify::Disclosure::public_ : classify::Disclosure::local_only;
}

//失敗の行に出す種類の名前 (Node 版の error.name に当たる)。例外の文面は出さない (応答本文やカードの内容が載りうる)
std::string error_name(const std::exception& error) {
	if (dynamic_cast<const classify::ClassificationError*>(&error) != nullptr) return "ClassificationError";
	if (dynamic_cast<const domain::ValidationError*>(&error) != nullptr) return "ValidationError";
	if (dynamic_cast<const pg::StatementRejected*>(&error) != nullptr) return "StatementRejected";
	return "Error";
}

}

SeatProposalService::SeatProposalService(SeatProposalServiceOptions options)
	: seats_(options.seats), cards_(options.cards), classifier_(options.classifier), stdout_(std::move(options.stdout_sink)) {
	if (!stdout_) stdout_ = [](std::string_view) {};
}

GenerateSeatProposalsResult SeatProposalService::generate(std::int64_t limit) {
	if (classifier_ == nullptr) throw std::logic_error("seat proposals need a classifier; none is configured for this process");
	const auto rows = seats_.list_unclassified(limit);
	const auto labels = seat_classifier_labels();
	GenerateSeatProposalsResult result;
	result.scanned = static_cast<std::int64_t>(rows.size());
	const std::string total = std::to_string(rows.size());
	for (std::size_t index = 0; index < rows.size(); ++index) {
		const auto& row = rows[index];
		const std::string position = "[seats] " + std::to_string(index + 1) + "/" + total + " " + row.id;
		try {
			classify::ChoiceRequest request;
			request.purpose = classify::ClassifyPurpose::seat_classify;
			request.instructions = INSTRUCTIONS;
			request.evidence = json::Value::object();
			request.evidence.set("situation", json::Value(row.situation));
			request.evidence.set("judgment", json::Value(row.judgment));
			request.disclosure = disclosure_of(row.visibility);
			request.labels = labels;
			const auto judgment = classifier_->choice(request);
			const auto seat = to_proposed_seat(judgment.label);
			if (seats_.insert_proposal(row.id, seat, judgment.confidence)) result.proposed += 1;
			stdout_(position + " -> " + seat.value_or("none") + "\n");
		} catch (const std::exception& error) {
			result.failed += 1;
			stdout_(position + " failed (" + error_name(error) + "); skipping\n");
		}
	}
	return result;
}

std::vector<domain::SeatProposal> SeatProposalService::list(const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset) {
	return seats_.list_proposals(status, limit, offset);
}

domain::SeatProposal SeatProposalService::decide(const std::string& card_id, const domain::SeatDecision& decision) {
	const auto card = cards_.get_by_id(card_id);
	if (!card) throw cards::CardNotFoundError(card_id);
	//discard 済みは active の一覧から外れるので席を決めない (spec/feature/operations.md §14)
	if (card->discarded_at) throw cards::CardDiscardedError(card_id);
	const auto proposal = seats_.get_proposal(card_id);
	if (!proposal) throw SeatDecisionConflictError("No seat proposal for " + card_id);
	const auto plan = plan_seat_decision(*proposal, decision);
	if (!plan) throw SeatDecisionConflictError(plan.error());
	seats_.apply_decision(card_id, plan->status, plan->decided_seat, plan->card_seat, decision.decided_by);
	auto updated = seats_.get_proposal(card_id);
	if (!updated) throw std::runtime_error("Seat proposal for " + card_id + " disappeared");
	return std::move(*updated);
}

SeatCoverage SeatProposalService::coverage() { return seats_.coverage(); }

std::map<std::string, std::string> SeatProposalService::seats_of(const std::vector<std::string>& card_ids) { return seats_.seats_of(card_ids); }

}
