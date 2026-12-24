// Domain: judgment-outcome
#pragma once
//card_outcomes の永続化の PostgreSQL 版 (src/outcome/outcome-repository.ts の移植、spec/feature/judgment-outcome.md §2、W4b-1)
//  1 枚に 1 行。書き直しは上書き (最後に書いた人と時刻が残る)
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "clock/now_ms.hpp"
#include "domain/outcome.hpp"
#include "outcome/outcome_stats.hpp"
#include "pg/session.hpp"

namespace gn::outcome {

struct OutcomeStatsFilter {
	std::optional<std::int64_t> from;	//判断日 (clone_cards.created_at) の下限 (含む、epoch ms)
	std::optional<std::int64_t> to;		//判断日の上限 (含まない)
};

class PgCardOutcomeRepository {
public:
	explicit PgCardOutcomeRepository(pg::Session& session, clock::Clock clock = {});

	//verdict・via が統制語彙の外なら domain::ValidationError (何も書かない)。時刻はサーバの時計で付ける
	domain::CardOutcome upsert(const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via);
	std::optional<domain::CardOutcome> get(const std::string& card_id);
	//一覧表示用。カード 1 枚ごとに問い合わせない。outcome の無いカードは結果に入らない
	std::map<std::string, domain::CardOutcome> get_many(const std::vector<std::string>& card_ids);
	//席 × verdict の件数。席の無いカードは seat = null の行に入る。期間は判断日で切る。discard 済みのカードは数えない
	std::vector<OutcomeStatRow> stat_rows(const OutcomeStatsFilter& filter);

private:
	pg::Session& session_;
	clock::Clock clock_;
};

}
