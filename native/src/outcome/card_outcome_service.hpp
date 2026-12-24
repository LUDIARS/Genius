// Domain: judgment-outcome
#pragma once
//outcome の記録と照会 (src/outcome/outcome-service.ts の移植、spec/feature/judgment-outcome.md §2・§5、W4b-1)
//  無いカードは評価と同じ cards::CardNotFoundError。退役・置き換え済みのカードにも書ける
//  (判断の結果は、カードが退役しても「その判断が当たったか」の記録として意味を持つ)
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "cards/pg_card_repository.hpp"
#include "domain/outcome.hpp"
#include "outcome/outcome_stats.hpp"
#include "outcome/pg_card_outcome_repository.hpp"

namespace gn::outcome {

//@implements SPEC-GENIUS-OUTCOME-RECORD
class CardOutcomeService {
public:
	CardOutcomeService(cards::PgCardRepository& cards, PgCardOutcomeRepository& outcomes);

	//無いカードは cards::CardNotFoundError、discard 済みは cards::CardDiscardedError
	domain::CardOutcome record(const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via);
	std::optional<domain::CardOutcome> get(const std::string& card_id);
	std::map<std::string, domain::CardOutcome> get_many(const std::vector<std::string>& card_ids);
	//from >= to なら std::out_of_range ("from must be earlier than to")
	//@implements SPEC-GENIUS-OUTCOME-STATS
	OutcomeStats stats(const OutcomeStatsQuery& query);

private:
	cards::PgCardRepository& cards_;
	PgCardOutcomeRepository& outcomes_;
};

}
