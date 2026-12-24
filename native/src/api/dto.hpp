// Domain: http-api
//@spec HTTP API (port 4230, Hono)
#pragma once
//HTTP の応答の JSON の形 (Node 版の DTO と同じ項目)。null を取る項目は必ず null で出す (省略しない)
#include "domain/card.hpp"
#include "domain/category.hpp"
#include "domain/feedback.hpp"
#include "domain/outcome.hpp"
#include "domain/outcome_proposal.hpp"
#include "domain/seat.hpp"
#include "ingest/ingest_types.hpp"
#include "json/value.hpp"
#include "outcome/outcome_stats.hpp"
#include "query/query_types.hpp"
#include "questions/question_answer_service.hpp"
#include "questions/question_types.hpp"
#include "seats/pg_seat_repository.hpp"
#include "services/health_service.hpp"
#include "stats/pg_stats_repository.hpp"

namespace gn::api {

json::Value to_json(std::int64_t value);
json::Value to_json(const std::optional<std::int64_t>& value);
json::Value to_json(const std::optional<std::string>& value);
json::Value to_json(const std::vector<std::string>& values);

json::Value to_json(const domain::CloneCard& card);
json::Value to_json(const query::QueryResult& result);
json::Value to_json(const domain::CardCategory& category);
json::Value to_json(const domain::CardFeedbackSummary& summary);
json::Value to_json(const domain::CardFeedbackEntry& entry);
json::Value to_json(const domain::CardOutcome& outcome);
json::Value to_json(const outcome::OutcomeStats& stats);
json::Value to_json(const domain::SeatProposal& proposal);
json::Value to_json(const seats::SeatCoverage& coverage);
json::Value to_json(const stats::CloneStats& stats);
json::Value to_json(const stats::PublicExportCard& card);
json::Value to_json(const ingest::IngestRunRecord& run);
json::Value to_json(const questions::QuestionQueueEntry& question);
json::Value to_json(const questions::QuestionAnswerRecord& answer);
json::Value to_json(const questions::AnswerQuestionResult& result);
json::Value to_json(const services::ReadinessStatus& status);
//案の 1 件 (outcome-lifelog.md §6.1)。外へ転送してよいのは evidenceSummary・verdict・confidence だけ
json::Value to_json(const domain::OutcomeProposal& proposal);
json::Value to_json(const domain::OutcomeProposalStats& stats);

template <class T>
json::Value list_json(const std::vector<T>& items) {
	json::Value::Array out;
	out.reserve(items.size());
	for (const T& item : items) out.push_back(to_json(item));
	return json::Value(std::move(out));
}

}
