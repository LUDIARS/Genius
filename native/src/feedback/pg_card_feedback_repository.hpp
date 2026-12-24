// Domain: cli-and-eval
#pragma once
//card_feedback の記録と集計の PostgreSQL 版 (src/feedback/feedback-repository.ts の移植、W4b-1)
//  アーカイブの判定は持たない (archive_policy)。ここは記録と集計だけ
//  - created_at は評価の再有効化の境界にも使うので、同じミリ秒に何件来てもカードの中では必ず増やす
//  - 同じ created_at の中の新しい順は v15 の seq (SQLite 版の rowid に当たる)
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "clock/now_ms.hpp"
#include "domain/feedback.hpp"
#include "ids/ulid.hpp"
#include "pg/session.hpp"

namespace gn::feedback {

struct PgCardFeedbackRepositoryOptions {
	ids::IdFactory id_factory;	//空なら ULID
	clock::Clock clock;			//空なら now_ms
};

class PgCardFeedbackRepository {
public:
	explicit PgCardFeedbackRepository(pg::Session& session, PgCardFeedbackRepositoryOptions options = {});

	//rating が統制語彙の外なら domain::ValidationError (何も書かない)
	domain::CardFeedbackEntry record(const std::string& card_id, const domain::RecordCardFeedbackInput& input);
	//1 枚分の集計。since を渡すとそれより新しい評価だけを数える (人が戻した後の再アーカイブの抑止)
	domain::CardFeedbackSummary summary(const std::string& card_id, std::optional<std::int64_t> since = std::nullopt);
	//複数のカードの集計を 1 本の文で引く (全期間)。評価の無いカードは結果に入らない
	std::map<std::string, domain::CardFeedbackSummary> summaries(const std::vector<std::string>& card_ids);
	//直近の評価 (新しい順)。note を含むので loopback の閲覧経路からだけ使う。limit が 1 未満なら std::invalid_argument
	std::vector<domain::CardFeedbackEntry> recent(const std::string& card_id, std::int64_t limit = 20);

private:
	pg::Session& session_;
	ids::IdFactory id_factory_;
	clock::Clock clock_;
};

}
