// Domain: service-runtime
#include "runtime/api_backend.hpp"

#include <utility>

#include "cards/pg_card_repository.hpp"
#include "cards/pg_card_revision_repository.hpp"
#include "categories/pg_category_repository.hpp"
#include "feedback/card_feedback_service.hpp"
#include "feedback/pg_card_feedback_repository.hpp"
#include "outcome/card_outcome_service.hpp"
#include "outcome/outcome_proposal_service.hpp"
#include "outcome/pg_card_outcome_repository.hpp"
#include "pg/session.hpp"
#include "seats/pg_seat_repository.hpp"
#include "seats/seat_proposal_service.hpp"
#include "stats/pg_stats_repository.hpp"

namespace gn::runtime {
namespace {

class LongCall {
public:
	explicit LongCall(std::atomic<int>& calls) : calls_(calls) {
		int running = calls_.load();
		do {
			if (running >= MAX_LONG_CALLS) throw api::ApiBusyError();
		} while (!calls_.compare_exchange_weak(running, running + 1));
	}
	~LongCall() { --calls_; }
	LongCall(const LongCall&) = delete;
	LongCall& operator=(const LongCall&) = delete;

private:
	std::atomic<int>& calls_;
};

//公開の確認 (LLM) か埋め込みのやり直しが要りうる訂正か。退役・置き換え・確信度などの記録だけの訂正は、混んでいても通す
bool waits_for_model(const domain::CardPatch& patch) {
	return patch.domain || patch.visibility || patch.situation || patch.judgment || patch.rationale || patch.tags;
}

//1 回の呼び出しの間だけ生きる、評価・outcome・席の service (接続 1 本を分け合う)
struct FeedbackScope {
	pg::Session session;
	cards::PgCardRepository cards;
	feedback::PgCardFeedbackRepository feedback;
	cards::PgCardRevisionRepository revisions;
	feedback::CardFeedbackService service;

	explicit FeedbackScope(const ApiBackendOptions& options)
		: session(options.pool), cards(session, { .id_factory = {}, .clock = options.clock }),
		  feedback(session, { .id_factory = {}, .clock = options.clock }), revisions(session, { .id_factory = {}, .clock = options.clock }),
		  service(session, cards, feedback, revisions, options.thresholds) {}
};

struct OutcomeScope {
	pg::Session session;
	cards::PgCardRepository cards;
	outcome::PgCardOutcomeRepository outcomes;
	outcome::CardOutcomeService service;

	explicit OutcomeScope(const ApiBackendOptions& options)
		: session(options.pool), cards(session, { .id_factory = {}, .clock = options.clock }), outcomes(session, options.clock), service(cards, outcomes) {}
};

struct SeatScope {
	pg::Session session;
	cards::PgCardRepository cards;
	seats::PgSeatRepository seats;
	seats::SeatProposalService service;

	explicit SeatScope(const ApiBackendOptions& options)
		: session(options.pool), cards(session, { .id_factory = {}, .clock = options.clock }), seats(session, options.clock),
		  service({ .seats = seats, .cards = cards, .classifier = options.classifier, .stdout_sink = {} }) {}
};

}

ApiBackend::ApiBackend(ApiBackendOptions options)
	: options_(std::move(options)),
	  cards_({ .pool = options_.pool, .embedder = options_.embedder, .public_card_gate = options_.public_card_gate, .clock = options_.clock,
		  .group_cache = options_.group_cache }),
	  vectors_(options_.pool, options_.embedder.dimension()),
	  query_({ .embedder = options_.embedder, .vectors = vectors_, .query_log = options_.query_log, .warning_sink = options_.warning_sink }),
	  health_(cards_, options_.embedder, options_.build_stale, options_.warning_sink),
	  questions_({ .pool = options_.pool, .cards = cards_, .llm = options_.llm, .warning_sink = options_.warning_sink,
		  .queue = { .clock = options_.clock, .id_factory = {} } }) {
	feedback::assert_archive_thresholds(options_.thresholds);
}

domain::CardOutcome ApiBackend::record_outcome(const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via) {
	return OutcomeScope(options_).service.record(card_id, input, via);
}

api::ApiServices ApiBackend::services(api::IngestApi ingest) {
	api::ApiServices out;
	out.health.ready = [this] { return health_.ready(); };
	out.health.version = options_.service_version;
	out.query.query_many = [this](const std::vector<query::QueryInput>& inputs) { return query_.query_many(inputs); };
	out.cards.list = [this](const cards::CardListFilters& filters) { return cards_.list(filters); };
	out.cards.get = [this](const std::string& id) { return cards_.get(id); };
	out.cards.create = [this](const services::ManualCardInput& input) {
		const LongCall slot(long_calls_);
		return cards_.create_manual(input);
	};
	out.cards.patch = [this](const std::string& id, const domain::CardPatch& patch, const std::string& changed_by) {
		std::optional<LongCall> slot;
		if (waits_for_model(patch)) slot.emplace(long_calls_);
		return cards_.patch(id, patch, changed_by);
	};
	out.cards.supersede_chain = [this](const std::string& id) { return cards_.supersede_chain(id); };
	out.categories = categories_api();
	out.ingest = std::move(ingest);
	out.stats = stats_api();
	out.feedback = feedback_api();
	out.outcome = outcome_api();
	out.outcome_proposals = outcome_proposals_api();
	out.seats = seats_api();
	out.questions = questions_api();
	return out;
}

api::CategoriesApi ApiBackend::categories_api() {
	return {
		.list = [this] {
			pg::Session session(options_.pool);
			return categories::PgCategoryRepository(session).list();
		},
		.create = [this](const domain::CreateCategoryInput& input) {
			pg::Session session(options_.pool);
			return categories::PgCategoryRepository(session, { .clock = options_.clock }).create(input);
		},
		.find_unknown = [this](const std::vector<std::string>& names) {
			pg::Session session(options_.pool);
			return categories::PgCategoryRepository(session).find_unknown(names);
		},
	};
}

api::StatsApi ApiBackend::stats_api() {
	return {
		.get = [this] {
			pg::Session session(options_.pool);
			return stats::PgStatsRepository(session).get();
		},
		.export_public = [this](const std::optional<std::string>& category) {
			pg::Session session(options_.pool);
			return stats::PgStatsRepository(session).export_public(category);
		},
	};
}

api::FeedbackApi ApiBackend::feedback_api() {
	return {
		.record = [this](const std::string& card_id, const domain::RecordCardFeedbackInput& input, bool public_only) {
			return FeedbackScope(options_).service.record(card_id, input, { .public_only = public_only });
		},
		.view = [this](const std::string& card_id, std::int64_t recent_limit) {
			FeedbackScope scope(options_);
			api::CardFeedbackView view;
			view.summary = scope.service.summary(card_id);
			view.recent = scope.service.recent(card_id, recent_limit);
			view.archived_by_feedback = scope.service.is_archived_by_feedback(card_id);
			return view;
		},
		.summaries = [this](const std::vector<std::string>& card_ids) { return FeedbackScope(options_).service.summaries(card_ids); },
	};
}

api::OutcomeApi ApiBackend::outcome_api() {
	return {
		.record = [this](const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via) {
			return record_outcome(card_id, input, via);
		},
		.get = [this](const std::string& card_id) { return OutcomeScope(options_).service.get(card_id); },
		.get_many = [this](const std::vector<std::string>& card_ids) { return OutcomeScope(options_).service.get_many(card_ids); },
		.stats = [this](const outcome::OutcomeStatsQuery& query) { return OutcomeScope(options_).service.stats(query); },
	};
}

api::OutcomeProposalsApi ApiBackend::outcome_proposals_api() {
	return {
		.list = [this](const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset) {
			pg::Session session(options_.pool);
			return outcome::OutcomeProposalService(session, options_.clock).list(status, limit, offset);
		},
		.decide = [this](const std::string& card_id, const domain::OutcomeProposalDecision& decision) {
			pg::Session session(options_.pool);
			return outcome::OutcomeProposalService(session, options_.clock).decide(card_id, decision);
		},
		.stats = [this] {
			pg::Session session(options_.pool);
			return outcome::OutcomeProposalService(session, options_.clock).stats();
		},
	};
}

api::SeatsApi ApiBackend::seats_api() {
	return {
		.generate = [this](std::int64_t limit) {
			const LongCall slot(long_calls_);
			return SeatScope(options_).service.generate(limit);
		},
		.list = [this](const std::optional<std::string>& status, std::int64_t limit, std::int64_t offset) {
			return SeatScope(options_).service.list(status, limit, offset);
		},
		.decide = [this](const std::string& card_id, const domain::SeatDecision& decision) {
			return SeatScope(options_).service.decide(card_id, decision);
		},
		.coverage = [this] { return SeatScope(options_).service.coverage(); },
		.seats_of = [this](const std::vector<std::string>& card_ids) { return SeatScope(options_).service.seats_of(card_ids); },
	};
}

api::QuestionsApi ApiBackend::questions_api() {
	return {
		.list = [this](const questions::ListQuestionsInput& input) { return questions_.list(input); },
		.get = [this](const std::string& id) { return questions_.get(id); },
		.answer = [this](const questions::AnswerQuestionInput& input) {
			const LongCall slot(long_calls_);
			return questions_.answer(input);
		},
		.dismiss = [this](const std::string& id) { return questions_.dismiss(id); },
	};
}

}
