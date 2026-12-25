// Domain: service-runtime
#pragma once
//HTTP の口 (api::ApiServices) の実体を PostgreSQL の service と repository で組む (src/runtime/create-runtime.ts の services の部分)
//  - どの口も呼び出しごとに pool から接続を借りる。HTTP のスレッドから同時に呼ばれてよい
//  - LLM と埋め込みを待つ呼び出し (カードの追加と中身の訂正・回答・席の提案づくり) は、合わせて同時に MAX_LONG_CALLS 本まで。それより
//    多い呼び出しは、分の単位で黙って待たせずに api::ApiBusyError で断る (HTTP では 503)。待つ間も接続を 1 本持つものがあるので、
//    pool を使い切ってほかの要求を止めないためでもある。ingest とその後の処理は数えない (接続の数は別に見込んである)
//  - 評価・outcome・席は CardService ではなく repository を直接見る (1 件ごとに埋め込み直しの判定を走らせない、card-feedback.md §4)
#include <atomic>
#include <optional>
#include <string>

#include <portus/db.hpp>

#include "api/services.hpp"
#include "cards/card_group_cache.hpp"
#include "classify/classifier.hpp"
#include "clock/now_ms.hpp"
#include "distill/distill_llm.hpp"
#include "distill/public_card_gate.hpp"
#include "embedding/types.hpp"
#include "feedback/archive_policy.hpp"
#include "log/warning_sink.hpp"
#include "query/query_service.hpp"
#include "services/card_service.hpp"
#include "services/health_service.hpp"
#include "services/pg_query_vector_port.hpp"
#include "services/question_queue_service.hpp"

namespace gn::runtime {

inline constexpr int MAX_LONG_CALLS = 2;

//参照で受け取るものは ApiBackend より長く生きること
struct ApiBackendOptions {
	portus::DbPool& pool;
	embedding::EmbeddingClient& embedder;
	distill::PublicCardGate& public_card_gate;
	distill::DistillLlm& llm;
	classify::Classifier* classifier = nullptr;	//nullptr なら席の提案づくりだけが使えない
	query::QueryLogPort* query_log = nullptr;
	feedback::ArchiveThresholds thresholds = feedback::DEFAULT_ARCHIVE_THRESHOLDS;
	cards::CardGroupCacheOptions group_cache{};
	bool build_stale = false;
	std::string service_version = "unknown";	///api/health で名乗る版
	clock::Clock clock{};
	log::WarningSink warning_sink{};	//空なら stderr
};

class ApiBackend {
public:
	explicit ApiBackend(ApiBackendOptions options);
	ApiBackend(const ApiBackend&) = delete;
	ApiBackend& operator=(const ApiBackend&) = delete;

	services::CardService& cards() { return cards_; }
	services::QuestionQueueService& questions() { return questions_; }
	domain::CardOutcome record_outcome(const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via);

	//ingest の口は呼び出し側が渡す。返した口は ApiBackend より長く使わないこと
	api::ApiServices services(api::IngestApi ingest);

private:
	api::CategoriesApi categories_api();
	api::StatsApi stats_api();
	api::FeedbackApi feedback_api();
	api::OutcomeApi outcome_api();
	api::OutcomeProposalsApi outcome_proposals_api();
	api::SeatsApi seats_api();
	api::QuestionsApi questions_api();

	ApiBackendOptions options_;
	services::CardService cards_;
	services::PgQueryVectorPort vectors_;
	query::QueryService query_;
	services::HealthService health_;
	services::QuestionQueueService questions_;
	std::atomic<int> long_calls_{ 0 };	//今動いている長い呼び出しの数
};

}
