// Domain: cli-and-eval
#include "feedback/card_feedback_service.hpp"

#include "cards/card_discarded_error.hpp"
#include "cards/card_not_found_error.hpp"
#include "feedback/card_feedback_not_allowed_error.hpp"

namespace gn::feedback {

CardFeedbackService::CardFeedbackService(pg::Session& session, cards::PgCardRepository& cards, PgCardFeedbackRepository& feedback,
	cards::PgCardRevisionRepository& revisions, ArchiveThresholds thresholds)
	: session_(session), cards_(cards), feedback_(feedback), revisions_(revisions), thresholds_(thresholds) {
	assert_archive_thresholds(thresholds_);
}

RecordFeedbackResult CardFeedbackService::record(const std::string& card_id, const domain::RecordCardFeedbackInput& input,
	const RecordFeedbackOptions& options) {
	return session_.transaction([&] {
		const auto card = cards_.get_by_id_for_update(card_id);
		if (!card) throw cards::CardNotFoundError(card_id);
		if (card->discarded_at) throw cards::CardDiscardedError(card_id);
		//MCP は public のカードしか返さない。そこへ sensitive の id が来たのは別の経路の id を持ち込んでいるので、黙って受けない
		if (options.public_only && card->visibility != "public") throw CardFeedbackNotAllowedError(card_id);

		RecordFeedbackResult result;
		result.entry = feedback_.record(card_id, input);
		//表示用の集計は全期間。アーカイブの判定だけが抑止時刻より後に絞られる
		result.summary = feedback_.summary(card_id);
		const auto since = cards_.feedback_reset_at(card_id);
		const auto judging = since ? feedback_.summary(card_id, since) : result.summary;
		result.archived = !card->retired_at && should_archive(judging, thresholds_) ? cards_.archive_by_feedback(card_id) : false;
		if (result.archived) revisions_.record(card_id, { "retired_at", "retired_reason" }, "api");
		return result;
	});
}

domain::CardFeedbackSummary CardFeedbackService::summary(const std::string& card_id) {
	require_card(card_id);
	return feedback_.summary(card_id);
}

std::map<std::string, domain::CardFeedbackSummary> CardFeedbackService::summaries(const std::vector<std::string>& card_ids) {
	return feedback_.summaries(card_ids);
}

std::vector<domain::CardFeedbackEntry> CardFeedbackService::recent(const std::string& card_id, std::int64_t limit) {
	require_card(card_id);
	return feedback_.recent(card_id, limit);
}

bool CardFeedbackService::is_archived_by_feedback(const std::string& card_id) {
	require_card(card_id);
	return cards_.is_archived_by_feedback(card_id);
}

void CardFeedbackService::require_card(const std::string& card_id) {
	if (!cards_.get_by_id(card_id)) throw cards::CardNotFoundError(card_id);
}

}
