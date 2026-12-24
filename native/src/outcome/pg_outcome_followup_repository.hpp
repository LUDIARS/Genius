// Domain: judgment-outcome
#pragma once
//「結果は?」の配信の記録 (card_outcome_followups) の PostgreSQL 版 (src/outcome/followup-repository.ts の移植、
//spec/feature/judgment-outcome.md §3、W4b-1)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "clock/now_ms.hpp"
#include "domain/card.hpp"
#include "outcome/followup_window.hpp"
#include "pg/session.hpp"

namespace gn::outcome {

struct OutcomeFollowup {
	std::string card_id;
	std::string discord_message_id;
	std::int64_t asked_at = 0;
	std::optional<std::int64_t> answered_at;

	bool operator==(const OutcomeFollowup&) const = default;
};

class PgOutcomeFollowupRepository {
public:
	explicit PgOutcomeFollowupRepository(pg::Session& session, clock::Clock clock = {});

	//訊く対象: active で、outcome が無く、まだ一度も訊いていないカード。古い判断から順に limit 枚。
	//limit が 1 以上の安全な整数でなければ std::out_of_range
	std::vector<domain::CloneCard> list_due(const FollowupWindow& window, std::int64_t limit);
	void mark_asked(const std::string& card_id, const std::string& discord_message_id);
	std::optional<OutcomeFollowup> find_by_discord_message_id(const std::string& discord_message_id);
	//未回答のものだけを回答済みにする (回答済みの時刻は上書きしない)
	void mark_answered(const std::string& card_id);
	//返信の取り込みを始める位置 (未回答の最古の配信時刻)。カーソルを別に覚えない
	std::optional<std::int64_t> earliest_outstanding_asked_at();

private:
	pg::Session& session_;
	clock::Clock clock_;
};

}
