// Domain: judgment-outcome
#pragma once
//行動ログからの outcome の案 (card_outcome_proposals) と、案づくりの実行の記録 (card_outcome_proposal_attempts) の永続化
//(spec/feature/outcome-lifelog.md §5.2、W4c)。判定と規則は持たない
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "clock/now_ms.hpp"
#include "domain/card.hpp"
#include "domain/outcome_proposal.hpp"
#include "outcome/followup_window.hpp"
#include "pg/session.hpp"

namespace gn::outcome {

//1 枚のカードの案づくり 1 回の結果。行動ログの中身は残さず、結果の種類とエラーの型の名前だけを残す
struct OutcomeProposalAttempt {
	std::string card_id;
	std::string result;	//"proposed" | "unknown" | "failed"
	std::optional<std::string> error_type{};	//failed のときだけ
	std::vector<std::string> skipped_kinds{};
	std::int64_t started_at = 0;
};

class PgOutcomeProposalRepository {
public:
	explicit PgOutcomeProposalRepository(pg::Session& session, clock::Clock clock = {});

	//案を作る対象: 窓の中の active なカードで、outcome も案も無く、unknown と決まってもいないもの。失敗の少ない順、同じなら古い順
	//(「結果は?」を訊き終えたカードも、前の回に失敗していれば拾い直す)。limit が 1 以上の安全な整数でなければ std::out_of_range
	std::vector<domain::CloneCard> list_targets(const FollowupWindow& window, std::int64_t limit);
	//案を保存する (同じカードの前の案は上書き)。人が confirm か correct で決めた案と、もう outcome のあるカードには書かずに false
	bool save(const domain::OutcomeProposalDraft& draft);
	void record_attempt(const OutcomeProposalAttempt& attempt);
	std::optional<domain::OutcomeProposal> get(const std::string& card_id);
	//行を FOR UPDATE で押さえて読む (transaction の中で使う)
	std::optional<domain::OutcomeProposal> get_for_update(const std::string& card_id);
	//status = null は全件。discard 済みのカードは除く。案を作った順
	std::vector<domain::OutcomeProposal> list(const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset);
	//proposed の案に人の決めたことを書く。もう proposed でなければ std::runtime_error
	void mark_decided(const std::string& card_id, const std::string& status, const std::optional<std::string>& decided_verdict, const std::string& decided_by);
	domain::OutcomeProposalStats stats();

private:
	pg::Session& session_;
	clock::Clock clock_;
};

}
