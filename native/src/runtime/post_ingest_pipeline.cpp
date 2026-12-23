#include "runtime/post_ingest_pipeline.hpp"

#include <map>
#include <utility>

#include "cards/pg_card_repository.hpp"
#include "outcome/create_outcome_followup_relay.hpp"
#include "outcome/lifelog/create_outcome_proposer.hpp"
#include "outcome/lifelog/outcome_proposer.hpp"
#include "outcome/outcome_proposal_service.hpp"
#include "outcome/pg_outcome_followup_repository.hpp"
#include "pg/session.hpp"
#include "questions/contradiction_detector.hpp"
#include "questions/create_question_relay.hpp"
#include "questions/ended_session_question_sweeper.hpp"
#include "questions/ingest_question_hook.hpp"
#include "questions/pg_gap_repository.hpp"
#include "questions/pg_question_queue_repository.hpp"
#include "questions/pg_question_repository.hpp"
#include "questions/question_generation_service.hpp"
#include "readers/tier_two_jsonl_reader.hpp"
#include "sessions/transcript_session_origins.hpp"

namespace gn::runtime {
namespace {

//transcript から Concordia の session id を引けるリーダだけを集める
std::map<std::string, sessions::TranscriptSessionPort> transcript_ports(const readers::ReaderRegistry& registry) {
	std::map<std::string, sessions::TranscriptSessionPort> ports;
	for (const auto& [source, reader] : registry.entries()) {
		if (auto* transcripts = dynamic_cast<readers::TierTwoJsonlReader*>(reader.get())) {
			ports.emplace(source, [transcripts](const std::string& locator) { return transcripts->concordia_session_id_for(locator); });
		}
	}
	return ports;
}

//呼び出しごとに接続を借りて repository を作り、body に渡す
template <class Repository, class Body>
auto with_repository(portus::DbPool& pool, const clock::Clock& clock, Body body) {
	pg::Session session(pool);
	Repository repository(session, clock);
	return body(repository);
}

template <class Body>
auto with_queue(portus::DbPool& pool, const clock::Clock& clock, Body body) {
	pg::Session session(pool);
	questions::PgQuestionQueueRepository queue(session, { .clock = clock, .id_factory = {} });
	return body(queue);
}

}

PostIngestPipeline::PostIngestPipeline(PostIngestPipelineOptions options) : options_(std::move(options)) {
	if (options_.sessions != nullptr) sweeper_ = create_sweeper();
	question_relay_ = create_question_relay();
	proposer_ = outcome::create_outcome_proposer(options_.config, options_.pool,
		{ .fetch = options_.fetch, .clock = options_.clock, .warning_sink = options_.warning_sink });
	followup_relay_ = create_followup_relay();

	questions::IngestQuestionHookOptions hook;
	hook.generate = [this] { return generate_questions(); };
	if (sweeper_) hook.sweep_ended_sessions = [this] { return sweeper_->sweep(); };
	if (options_.query_log != nullptr) hook.prune_query_log = [log = options_.query_log](std::int64_t days) { return log->delete_expired(days); };
	hook.retention_days = options_.config.query_log.retention_days;
	if (question_relay_) {
		hook.relay = [this] {
			const questions::DiscordQuestionRelayResult result = question_relay_->run();
			return questions::RelayRunCounts{ .asked = result.asked, .answered = result.answered };
		};
	}
	if (followup_relay_) {
		hook.outcome_followups = [this] {
			const outcome::OutcomeFollowupRelayResult result = followup_relay_->run();
			return questions::OutcomeFollowupCounts{ .asked = result.asked, .recorded = result.recorded };
		};
	}
	if (proposer_) {
		hook.outcome_proposals = [this] {
			const outcome::OutcomeProposerCounts counts = proposer_->run();
			return questions::OutcomeProposalCounts{ .proposed = counts.proposed, .unknown = counts.unknown, .failed = counts.failed };
		};
	}
	hook.warning_sink = options_.warning_sink;
	hook_ = std::make_unique<questions::IngestQuestionHook>(std::move(hook));
}

PostIngestPipeline::~PostIngestPipeline() = default;

ingest::IngestRunQuestions PostIngestPipeline::on_run_completed(std::string_view status) {
	const std::scoped_lock lock(mutex_);
	return hook_->on_run_completed(status);
}

questions::QuestionGenerationResult PostIngestPipeline::generate_questions() {
	pg::Session session(options_.pool);
	questions::PgGapRepository gaps(session);
	questions::PgQuestionRepository repository(session, { .clock = options_.clock, .id_factory = {} });
	questions::ContradictionDetector contradictions({
		.embedder = options_.embedder,
		.gaps = gaps,
		.classifier = options_.classifier,
		.questions = repository,
		.situation_similarity_min = options_.config.contradiction.situation_similarity_min,
		.judgment_similarity_max = options_.config.contradiction.judgment_similarity_max,
		.contradiction_threshold = options_.config.classifier.contradiction_threshold,
		.warning_sink = options_.warning_sink,
	});
	questions::QuestionGenerationService generation({
		.config = options_.config.questions,
		.contradictions = [&contradictions](std::int64_t limit) { return contradictions.detect(limit); },
		.gaps = gaps,
		.llm = options_.llm,
		.public_card_gate = options_.public_card_gate,
		.questions = repository,
		.warning_sink = options_.warning_sink,
	});
	return generation.generate();
}

std::unique_ptr<questions::EndedSessionQuestionSweeper> PostIngestPipeline::create_sweeper() {
	origins_ = std::make_unique<sessions::TranscriptSessionOrigins>(transcript_ports(options_.readers));
	portus::DbPool& pool = options_.pool;
	const clock::Clock clock = options_.clock;
	return std::make_unique<questions::EndedSessionQuestionSweeper>(questions::EndedSessionQuestionSweeperOptions{
		.list_open = [&pool, clock](std::int64_t limit, std::int64_t offset) {
			return with_queue(pool, clock, [&](questions::PgQuestionQueueRepository& queue) {
				return queue.list({ .status = "open", .limit = limit, .offset = offset });
			});
		},
		.discard = [&pool, clock](const std::string& id, const std::string& reason) {
			return with_queue(pool, clock, [&](questions::PgQuestionQueueRepository& queue) { return queue.discard(id, reason); });
		},
		.card_by_id = [this](const std::string& id) { return options_.backend.cards().get(id); },
		.origins = *origins_,
		.sessions = *options_.sessions,
		.warning_sink = options_.warning_sink,
	});
}

std::unique_ptr<questions::DiscordQuestionRelay> PostIngestPipeline::create_question_relay() {
	portus::DbPool& pool = options_.pool;
	const clock::Clock clock = options_.clock;
	return questions::create_question_relay(options_.config, {
		.answer = [this](const questions::AnswerQuestionInput& input) { (void)options_.backend.questions().answer(input); },
		.queue = {
			.list_unasked = [&pool, clock](std::int64_t limit) {
				return with_queue(pool, clock, [&](questions::PgQuestionQueueRepository& queue) { return queue.list_unasked(limit); });
			},
			.mark_asked = [&pool, clock](const std::string& id, const std::string& message_id) {
				with_queue(pool, clock, [&](questions::PgQuestionQueueRepository& queue) { queue.mark_asked(id, message_id); });
			},
			.earliest_outstanding_asked_at = [&pool, clock] {
				return with_queue(pool, clock, [](questions::PgQuestionQueueRepository& queue) { return queue.earliest_outstanding_asked_at(); });
			},
			.find_by_discord_message_id = [&pool, clock](const std::string& message_id) {
				return with_queue(pool, clock, [&](questions::PgQuestionQueueRepository& queue) { return queue.find_by_discord_message_id(message_id); });
			},
		},
		.fetch = options_.fetch,
		.warning_sink = options_.warning_sink,
	});
}

std::unique_ptr<outcome::OutcomeFollowupRelay> PostIngestPipeline::create_followup_relay() {
	using Followups = outcome::PgOutcomeFollowupRepository;
	portus::DbPool& pool = options_.pool;
	const clock::Clock clock = options_.clock;
	outcome::OutcomeFollowupRelayWiring wiring{
		.followups = {
			.list_due = [&pool, clock](const outcome::FollowupWindow& window, std::int64_t limit) {
				return with_repository<Followups>(pool, clock, [&](Followups& followups) { return followups.list_due(window, limit); });
			},
			.mark_asked = [&pool, clock](const std::string& card_id, const std::string& message_id) {
				with_repository<Followups>(pool, clock, [&](Followups& followups) { followups.mark_asked(card_id, message_id); });
			},
			.find_by_discord_message_id = [&pool, clock](const std::string& message_id) {
				return with_repository<Followups>(pool, clock, [&](Followups& followups) { return followups.find_by_discord_message_id(message_id); });
			},
			.mark_answered = [&pool, clock](const std::string& card_id) {
				with_repository<Followups>(pool, clock, [&](Followups& followups) { followups.mark_answered(card_id); });
			},
			.earliest_outstanding_asked_at = [&pool, clock] {
				return with_repository<Followups>(pool, clock, [](Followups& followups) { return followups.earliest_outstanding_asked_at(); });
			},
		},
		.card_by_id = [this](const std::string& id) { return options_.backend.cards().get(id); },
		.record_outcome = [this](const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via) {
			(void)options_.backend.record_outcome(card_id, input, via);
		},
		.fetch = options_.fetch,
		.clock = clock,
		.warning_sink = options_.warning_sink,
	};
	if (proposer_) {
		using Proposals = outcome::OutcomeProposalService;
		wiring.proposals = outcome::OutcomeProposalPorts{
			.get = [&pool, clock](const std::string& card_id) {
				return with_repository<Proposals>(pool, clock, [&](Proposals& proposals) { return proposals.get(card_id); });
			},
			.decide = [&pool, clock](const std::string& card_id, const domain::OutcomeProposalDecision& decision) {
				with_repository<Proposals>(pool, clock, [&](Proposals& proposals) { (void)proposals.decide(card_id, decision); });
			},
		};
	}
	return outcome::create_outcome_followup_relay(options_.config, std::move(wiring));
}

}
