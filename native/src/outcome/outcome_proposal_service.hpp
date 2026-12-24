// Domain: judgment-outcome
#pragma once
//行動ログからの案の照会と確定 (spec/feature/outcome-lifelog.md §6・§7、W4c)。HTTP・CLI・「結果は?」の返信はどれもここを通る
//  confirm: 案のとおり outcome にする。correct: 人の書いた内容で outcome にし、案は rejected (決めた verdict は残す)。
//  reject: outcome は空のまま案だけを rejected にする (後で手で書ける)。
//  案の無いカード・決まった案・もう outcome のあるカードは OutcomeProposalConflictError (人の判断を上書きしない)
//@implements SPEC-GENIUS-OUTCOME-LIFELOG
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "cards/pg_card_repository.hpp"
#include "clock/now_ms.hpp"
#include "domain/outcome.hpp"
#include "domain/outcome_proposal.hpp"
#include "outcome/card_outcome_service.hpp"
#include "outcome/pg_card_outcome_repository.hpp"
#include "outcome/pg_outcome_proposal_repository.hpp"
#include "pg/session.hpp"

namespace gn::outcome {

struct OutcomeProposalDecisionResult {
	domain::OutcomeProposal proposal;
	std::optional<domain::CardOutcome> outcome;	//reject なら nullopt
};

class OutcomeProposalService {
public:
	explicit OutcomeProposalService(pg::Session& session, clock::Clock clock = {});

	std::optional<domain::OutcomeProposal> get(const std::string& card_id);
	//status が語彙の外なら domain::ValidationError、limit が 1 未満か offset が負なら std::out_of_range
	std::vector<domain::OutcomeProposal> list(const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset);
	//無いカードは cards::CardNotFoundError、discard 済みは cards::CardDiscardedError、入力の誤り (via が語彙の外など) は domain::ValidationError
	OutcomeProposalDecisionResult decide(const std::string& card_id, const domain::OutcomeProposalDecision& decision);
	domain::OutcomeProposalStats stats();

private:
	pg::Session& session_;
	cards::PgCardRepository cards_;
	PgCardOutcomeRepository outcomes_;
	CardOutcomeService outcome_service_;
	PgOutcomeProposalRepository proposals_;
};

}
