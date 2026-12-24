// Domain: cli-and-eval
#pragma once
//評価の記録とアーカイブの判定の接続点 (src/feedback/feedback-service.ts の移植、spec/feature/card-feedback.md §4、W4b-1)
//  規則は archive_policy、永続化は PgCardFeedbackRepository。ここは「記録する → 抑止時刻より後の集計を取る → 規則にかける → 落とす」だけ
//  record は 1 つの transaction で、カードの行を FOR UPDATE で押さえてから読む (Node 版の BEGIN IMMEDIATE に当たる:
//  同じカードへの評価が並んでも、集計とアーカイブの判定が他の評価を見落とさない)
#include <map>
#include <string>
#include <vector>

#include "cards/pg_card_repository.hpp"
#include "cards/pg_card_revision_repository.hpp"
#include "domain/feedback.hpp"
#include "feedback/archive_policy.hpp"
#include "feedback/pg_card_feedback_repository.hpp"
#include "pg/session.hpp"

namespace gn::feedback {

struct RecordFeedbackOptions {
	bool public_only = false;	//MCP のように public のカードしか見せていない経路はこれを立てる
};

struct RecordFeedbackResult {
	domain::CardFeedbackEntry entry;
	domain::CardFeedbackSummary summary;	//表示用 (全期間)
	bool archived = false;					//この評価でアーカイブしたか。既にアーカイブ済みなら false
};

class CardFeedbackService {
public:
	//thresholds は assert_archive_thresholds で確かめる (外れたら std::invalid_argument)
	CardFeedbackService(pg::Session& session, cards::PgCardRepository& cards, PgCardFeedbackRepository& feedback,
		cards::PgCardRevisionRepository& revisions, ArchiveThresholds thresholds = DEFAULT_ARCHIVE_THRESHOLDS);

	//無いカードは cards::CardNotFoundError、discard 済みは cards::CardDiscardedError、
	//public_only で public でないカードは CardFeedbackNotAllowedError (どれも何も書かない)
	RecordFeedbackResult record(const std::string& card_id, const domain::RecordCardFeedbackInput& input, const RecordFeedbackOptions& options = {});
	domain::CardFeedbackSummary summary(const std::string& card_id);
	std::map<std::string, domain::CardFeedbackSummary> summaries(const std::vector<std::string>& card_ids);
	std::vector<domain::CardFeedbackEntry> recent(const std::string& card_id, std::int64_t limit = 20);
	bool is_archived_by_feedback(const std::string& card_id);

private:
	void require_card(const std::string& card_id);

	pg::Session& session_;
	cards::PgCardRepository& cards_;
	PgCardFeedbackRepository& feedback_;
	cards::PgCardRevisionRepository& revisions_;
	ArchiveThresholds thresholds_;
};

}
