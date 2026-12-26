// Domain: ingest-pipeline
#pragma once
//ingest の run の後の処理 (IngestQuestionHook) を設定から組む (src/runtime/create-runtime.ts の completionHook の部分)
//  query_log の掃除 → 終わったセッションの質問の掃除 → 質問の生成 → Discord の中継 → 行動ログからの案 → 「結果は?」の配信
//  run は source が違えば同時に終わりうるので、後の処理は 1 本ずつ順に流す (Node 版は 1 本の queue を使い回し、重なった生成は
//  「already running」で落としていた。順番を待てば、その run で動いた穴も拾える)
#include <memory>
#include <mutex>

#include <portus/db.hpp>

#include "classify/classifier.hpp"
#include "clock/now_ms.hpp"
#include "config/types.hpp"
#include "distill/distill_llm.hpp"
#include "distill/public_card_gate.hpp"
#include "embedding/types.hpp"
#include "ingest/ingest_ports.hpp"
#include "log/warning_sink.hpp"
#include "net/fetch.hpp"
#include "query/pg_query_log_store.hpp"
#include "readers/registry.hpp"
#include "runtime/api_backend.hpp"
#include "sessions/session_status.hpp"

namespace gn::outcome {
class OutcomeFollowupRelay;
class OutcomeProposer;
}
namespace gn::questions {
class DiscordQuestionRelay;
class EndedSessionQuestionSweeper;
class IngestQuestionHook;
struct QuestionGenerationResult;
}
namespace gn::sessions {
class TranscriptSessionOrigins;
}

namespace gn::runtime {

//参照と pointer で受け取るものは PostIngestPipeline より長く生きること
struct PostIngestPipelineOptions {
	const config::LoadedGeniusConfig& config;
	portus::DbPool& pool;
	embedding::EmbeddingClient& embedder;
	classify::Classifier& classifier;
	distill::DistillLlm& llm;
	distill::PublicCardGate& public_card_gate;
	ApiBackend& backend;
	const readers::ReaderRegistry& readers;
	sessions::SessionStatusLookup* sessions = nullptr;	//nullptr = 終わったセッションの質問を外さない
	query::PgQueryLogStore* query_log = nullptr;
	net::Fetch fetch{};
	clock::Clock clock{};
	log::WarningSink warning_sink{};
};

// Thread-safety: on_run_completed は thread-safe で、1 本ずつ流す (その中から on_run_completed を呼ばない)。
class PostIngestPipeline final : public ingest::IngestCompletionHook {
public:
	explicit PostIngestPipeline(PostIngestPipelineOptions options);
	~PostIngestPipeline() override;

	ingest::IngestRunQuestions on_run_completed(std::string_view status, ingest::IngestRunFollower* follower) override;
	//質問の生成だけを 1 回回す
	questions::QuestionGenerationResult generate_questions();
	//行動ログからの案づくり。無効なら nullptr
	outcome::OutcomeProposer* outcome_proposer() { return proposer_.get(); }

private:
	std::unique_ptr<questions::EndedSessionQuestionSweeper> create_sweeper();
	std::unique_ptr<questions::DiscordQuestionRelay> create_question_relay();

	PostIngestPipelineOptions options_;
	std::unique_ptr<sessions::TranscriptSessionOrigins> origins_;
	std::unique_ptr<questions::EndedSessionQuestionSweeper> sweeper_;
	std::unique_ptr<questions::DiscordQuestionRelay> question_relay_;
	std::unique_ptr<outcome::OutcomeProposer> proposer_;
	std::unique_ptr<outcome::OutcomeFollowupRelay> followup_relay_;
	std::unique_ptr<questions::IngestQuestionHook> hook_;
	std::mutex mutex_;
};

}
