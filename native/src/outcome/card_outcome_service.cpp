// Domain: judgment-outcome
#include "outcome/card_outcome_service.hpp"

#include <stdexcept>

#include "cards/card_discarded_error.hpp"
#include "cards/card_not_found_error.hpp"

namespace gn::outcome {

CardOutcomeService::CardOutcomeService(cards::PgCardRepository& cards, PgCardOutcomeRepository& outcomes) : cards_(cards), outcomes_(outcomes) {}

domain::CardOutcome CardOutcomeService::record(const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via) {
	const auto card = cards_.get_by_id(card_id);
	if (!card) throw cards::CardNotFoundError(card_id);
	//discard 済みは人間の判断を持たないので成果を積まない (spec/feature/operations.md §14)
	if (card->discarded_at) throw cards::CardDiscardedError(card_id);
	return outcomes_.upsert(card_id, input, via);
}

std::optional<domain::CardOutcome> CardOutcomeService::get(const std::string& card_id) {
	if (!cards_.get_by_id(card_id)) throw cards::CardNotFoundError(card_id);
	return outcomes_.get(card_id);
}

std::map<std::string, domain::CardOutcome> CardOutcomeService::get_many(const std::vector<std::string>& card_ids) {
	return outcomes_.get_many(card_ids);
}

OutcomeStats CardOutcomeService::stats(const OutcomeStatsQuery& query) {
	if (query.from && query.to && *query.from >= *query.to) throw std::out_of_range("from must be earlier than to");
	return summarize_outcome_stats(outcomes_.stat_rows({ .from = query.from, .to = query.to }), query);
}

}
