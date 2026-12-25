// Domain: http-api
#pragma once
//HTTP の経路が呼ぶ口 (src/api/contracts.ts の ApiServices)。実体は runtime が組み立て、テストは偽物を入れる
//  どの口も別々のスレッドから同時に呼ばれる。失敗は service の例外の型のまま投げ、status への写しは経路が行う
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "cards/card_rules.hpp"
#include "cards/supersede_chain.hpp"
#include "domain/card.hpp"
#include "domain/category.hpp"
#include "domain/feedback.hpp"
#include "domain/outcome.hpp"
#include "domain/outcome_proposal.hpp"
#include "domain/seat.hpp"
#include "feedback/card_feedback_service.hpp"
#include "ingest/ingest_types.hpp"
#include "outcome/outcome_proposal_service.hpp"
#include "outcome/outcome_stats.hpp"
#include "query/query_types.hpp"
#include "questions/pg_question_queue_repository.hpp"
#include "questions/question_answer_service.hpp"
#include "seats/pg_seat_repository.hpp"
#include "seats/seat_proposal_service.hpp"
#include "services/card_service.hpp"
#include "services/health_service.hpp"
#include "stats/pg_stats_repository.hpp"

namespace gn::api {

//同時に動かせる長い呼び出しの数を超えた。要求は正しく、少し待って出し直せば通る。HTTP では 503 と { "error": what() } になる
class ApiBusyError : public std::runtime_error {
public:
	ApiBusyError() : std::runtime_error("Genius is busy with other long requests; try again shortly") {}
};

struct HealthApi {
	std::function<services::ReadinessStatus()> ready;	//生存 (/healthz・/api/health) は経路だけで答える
	std::string version = "unknown";	//起動時に決めた、このプロセスの版
};

struct QueryApi {
	std::function<std::vector<query::QueryResult>(const std::vector<query::QueryInput>& inputs)> query_many;
};

struct CardsApi {
	std::function<std::vector<domain::CloneCard>(const cards::CardListFilters& filters)> list;
	std::function<std::optional<domain::CloneCard>(const std::string& id)> get;
	std::function<domain::CloneCard(const services::ManualCardInput& input)> create;
	std::function<std::optional<domain::CloneCard>(const std::string& id, const domain::CardPatch& patch, const std::string& changed_by)> patch;
	std::function<std::optional<cards::SupersedeChain>(const std::string& id)> supersede_chain;
};

struct CategoriesApi {
	std::function<std::vector<domain::CardCategory>()> list;
	std::function<domain::CardCategory(const domain::CreateCategoryInput& input)> create;
	std::function<std::vector<std::string>(const std::vector<std::string>& names)> find_unknown;
};

struct IngestApi {
	std::function<ingest::IngestRunRecord(const ingest::IngestOptions& options)> start;
	std::function<std::optional<ingest::IngestRunRecord>(const std::string& id)> status;
	std::function<std::int64_t(const std::vector<std::string>& sources)> unresolved_failures;
};

struct StatsApi {
	std::function<stats::CloneStats()> get;
	std::function<std::vector<stats::PublicExportCard>(const std::optional<std::string>& category)> export_public;
};

//1 枚のカードの評価の表示 (GET /cards/:id/feedback)
struct CardFeedbackView {
	domain::CardFeedbackSummary summary;
	std::vector<domain::CardFeedbackEntry> recent;
	bool archived_by_feedback = false;
};

struct FeedbackApi {
	std::function<feedback::RecordFeedbackResult(const std::string& card_id, const domain::RecordCardFeedbackInput& input, bool public_only)> record;
	std::function<CardFeedbackView(const std::string& card_id, std::int64_t recent_limit)> view;
	std::function<std::map<std::string, domain::CardFeedbackSummary>(const std::vector<std::string>& card_ids)> summaries;
};

struct OutcomeApi {
	std::function<domain::CardOutcome(const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via)> record;
	std::function<std::optional<domain::CardOutcome>(const std::string& card_id)> get;
	std::function<std::map<std::string, domain::CardOutcome>(const std::vector<std::string>& card_ids)> get_many;
	std::function<outcome::OutcomeStats(const outcome::OutcomeStatsQuery& query)> stats;
};

//行動ログからの案 (spec/feature/outcome-lifelog.md §6・§7。C++ 版だけ)
struct OutcomeProposalsApi {
	std::function<std::vector<domain::OutcomeProposal>(const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset)> list;
	std::function<outcome::OutcomeProposalDecisionResult(const std::string& card_id, const domain::OutcomeProposalDecision& decision)> decide;
	std::function<domain::OutcomeProposalStats()> stats;
};

struct SeatsApi {
	std::function<seats::GenerateSeatProposalsResult(std::int64_t limit)> generate;
	std::function<std::vector<domain::SeatProposal>(const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset)> list;
	std::function<domain::SeatProposal(const std::string& card_id, const domain::SeatDecision& decision)> decide;
	std::function<seats::SeatCoverage()> coverage;
	std::function<std::map<std::string, std::string>(const std::vector<std::string>& card_ids)> seats_of;
};

struct QuestionsApi {
	std::function<std::vector<questions::QuestionQueueEntry>(const questions::ListQuestionsInput& input)> list;
	std::function<std::optional<questions::QuestionQueueEntry>(const std::string& id)> get;
	std::function<questions::AnswerQuestionResult(const questions::AnswerQuestionInput& input)> answer;
	std::function<questions::QuestionQueueEntry(const std::string& id)> dismiss;
};

struct ApiServices {
	HealthApi health;
	QueryApi query;
	CardsApi cards;
	CategoriesApi categories;
	IngestApi ingest;
	StatsApi stats;
	FeedbackApi feedback;
	OutcomeApi outcome;
	OutcomeProposalsApi outcome_proposals;
	SeatsApi seats;
	QuestionsApi questions;
};

}
