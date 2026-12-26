// Domain: service-runtime
#include "runtime/genius_runtime.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

#include "categories/pg_category_repository.hpp"
#include "classify/create_classifier.hpp"
#include "config/service_version.hpp"
#include "distill/category_vocabulary.hpp"
#include "distill/create_distill_llm.hpp"
#include "distill/distillation_service.hpp"
#include "distill/public_card_gate.hpp"
#include "elegantia/create_elegantia_route.hpp"
#include "elegantia/pg_elegantia_outbox.hpp"
#include "elegantia/quality_router.hpp"
#include "embedding/cached_embedding_client.hpp"
#include "embedding/ollama_client.hpp"
#include "embedding/pg_model_registry.hpp"
#include "embedding/pooled_embedding_cache.hpp"
#include "ingest/create_run_notifier.hpp"
#include "ingest/concordia_run_notifier.hpp"
#include "ingest/distillation_service_distiller.hpp"
#include "ingest/ended_session_distiller.hpp"
#include "ingest/ingest_service.hpp"
#include "ingest/jsonl_ingest_logger.hpp"
#include "ingest/pg_ingest_failure_store.hpp"
#include "ingest/pg_ingest_run_store.hpp"
#include "ingest/pg_ingest_state_store.hpp"
#include "outcome/lifelog/outcome_proposer.hpp"
#include "pg/migrate.hpp"
#include "pg/pool.hpp"
#include "pg/session.hpp"
#include "query/create_query_log_store.hpp"
#include "query/pg_query_log_store.hpp"
#include "readers/registry.hpp"
#include "runtime/api_backend.hpp"
#include "runtime/post_ingest_pipeline.hpp"
#include "services/pg_distillation_card_gateway.hpp"
#include "sessions/concordia_session_status_client.hpp"

namespace gn::runtime {
namespace {

std::string read_distill_prompt(const config::LoadedGeniusConfig& config) {
	const std::filesystem::path path = std::filesystem::path(config.config_path).parent_path() / "prompts" / "distill.md";
	std::ifstream file(path, std::ios::binary);
	std::ostringstream text;
	if (file) text << file.rdbuf();
	if (!file || !text) throw std::runtime_error("Failed to read distillation prompt: " + path.string());
	return text.str();
}

readers::ReaderRegistry create_readers(const config::LoadedGeniusConfig& config, const net::Fetch& fetch) {
	const config::SourceConfig& sources = config.sources;
	return readers::create_reader_registry({
		.memory_dir = sources.memory_dir,
		.session_logs_dir = sources.session_logs_dir,
		.channel_archives_dir = sources.channel_archives_dir,
		.review_dir = sources.review_dir,
		.memoria_base_url = sources.memoria_base_url,
		.claude_projects_dir = sources.claude_projects_dir,
		.codex_sessions_dir = sources.codex_sessions_dir,
		.fetch = fetch,
	});
}

//終わったセッションの判断と質問を外すのは、Concordia で終わりを確かめられるときだけ (spec/feature/operations.md §14)
std::unique_ptr<sessions::ConcordiaSessionStatusClient> create_session_status(const config::LoadedGeniusConfig& config, const net::Fetch& fetch,
	const log::WarningSink& warning_sink) {
	if (!config.notify.concordia_base_url) {
		warning_sink("[sessions] ended-session discard is disabled (notify.concordiaBaseUrl is null)");
		return nullptr;
	}
	return std::make_unique<sessions::ConcordiaSessionStatusClient>(
		sessions::ConcordiaSessionStatusClientOptions{ .base_url = *config.notify.concordia_base_url, .fetch = fetch });
}

class RegistryResolver final : public ingest::ReaderResolver {
public:
	explicit RegistryResolver(const readers::ReaderRegistry& registry) : registry_(registry) {}
	readers::SourceReader* resolve(const std::string& source) override { return registry_.find(source); }

private:
	const readers::ReaderRegistry& registry_;
};

//使っているモデル。まだ登録が無ければ設定のもの
embedding::ActiveEmbeddingModel active_model(portus::DbPool& pool, const config::LoadedGeniusConfig& config, bool& registered) {
	pg::Session session(pool);
	const std::optional<embedding::ActiveEmbeddingModel> found = embedding::PgEmbeddingModelRegistry(session).get_active();
	registered = found.has_value();
	const embedding::ActiveEmbeddingModel model = found.value_or(embedding::ActiveEmbeddingModel{ config.embedding.model, config.embedding.dim });
	if (model.dimension != config.embedding.dim) {
		throw std::runtime_error("Active embedding dimension " + std::to_string(model.dimension) + " does not match index dimension "
			+ std::to_string(config.embedding.dim));
	}
	return model;
}

std::unique_ptr<portus::DbPool> migrated_pool(std::unique_ptr<portus::DbPool> pool, const clock::Clock& clock) {
	if (!pool) pool = pg::make_pool_from_environment({ .capacity = RUNTIME_POOL_CAPACITY });
	(void)pg::run_pg_migrations(*pool, pg::all_pg_migrations(), clock ? clock : clock::Clock(clock::now_ms));
	return pool;
}

}

//宣言の順に組み、逆の順に壊す。ingest は最後なので、走っている run が終わってから残りを壊す
struct GeniusRuntime::Impl {
	log::WarningSink warning_sink;
	config::LoadedGeniusConfig config;
	std::unique_ptr<portus::DbPool> pool;
	std::unique_ptr<embedding::OllamaEmbeddingClient> ollama;
	std::unique_ptr<embedding::PooledEmbeddingCache> embedding_cache;
	std::unique_ptr<embedding::CachedEmbeddingClient> embedder;
	std::unique_ptr<distill::DistillLlm> llm;
	std::unique_ptr<classify::Classifier> classifier;
	std::unique_ptr<distill::LlmPublicCardGate> gate;
	std::unique_ptr<query::PgQueryLogStore> query_log;
	std::unique_ptr<ApiBackend> backend;
	std::unique_ptr<elegantia::PgElegantiaOutbox> outbox;
	std::unique_ptr<elegantia::ElegantiaQualityRouter> elegantia_route;
	std::unique_ptr<services::PgDistillationCardGateway> gateway;
	std::unique_ptr<distill::DistillationService> distillation;
	std::unique_ptr<ingest::DistillationServiceDistiller> distiller;
	readers::ReaderRegistry readers;
	RegistryResolver reader_resolver{ readers };
	std::unique_ptr<sessions::ConcordiaSessionStatusClient> sessions;
	std::unique_ptr<ingest::EndedSessionDistiller> ended_session_distiller;
	std::unique_ptr<PostIngestPipeline> post_ingest;
	std::unique_ptr<ingest::PgIngestFailureStore> failures;
	std::unique_ptr<ingest::JsonlIngestLogger> logger;
	std::unique_ptr<ingest::ConcordiaRunNotifier> notifier;
	std::unique_ptr<ingest::PgIngestRunStore> runs;
	std::unique_ptr<ingest::PgIngestStateStore> state;
	std::unique_ptr<ingest::IngestService> ingest;
	api::ApiServices services;
	std::unique_ptr<api::ApiApp> app;

	explicit Impl(RuntimeOptions options)
		: warning_sink(options.warning_sink ? options.warning_sink : log::stderr_warning_sink()), config(config::load_config(options.config)),
		  pool(migrated_pool(std::move(options.pool), options.clock)) {
		if (!options.concordia_client_token.empty() && config.questions.discord_enabled) {
			//C++ 版の Concordia には質問を出して返信を読む口 (/v1/chat) が無い。質問は待ち行列に残り、HTTP の口から答えられる
			warning_sink("[questions] Concordia takes one-way notices only; questions stay in the queue (GENIUS_CONCORDIA_CLIENT_TOKEN is set)");
			config.questions.discord_enabled = false;
		}
		build_models(options);
		build_services(options);
		build_ingest(options);
		services = backend->services({
			.start = [this](const ingest::IngestOptions& input) { return ingest->start(input); },
			.status = [this](const std::string& id) { return ingest->status(id); },
			.unresolved_failures = [this](const std::vector<std::string>& sources) { return ingest->unresolved_failures(sources); },
		});
		//@implements SPEC-GENIUS-HTTP-ORIGIN-BOUNDARY
		app = std::make_unique<api::ApiApp>(services, api::ApiAppOptions{ .allowed_origins = config.server.allowed_origins, .warning_sink = warning_sink });
	}

	void build_models(RuntimeOptions& options) {
		bool registered = false;
		const embedding::ActiveEmbeddingModel model = active_model(*pool, config, registered);
		ollama = std::make_unique<embedding::OllamaEmbeddingClient>(embedding::OllamaEmbeddingClientOptions{
			.base_url = config.embedding.base_url,
			.model = model.model,
			.dimension = model.dimension,
			.fetch = options.fetch,
			.timeout_ms = std::nullopt,
			.num_gpu = config.embedding.num_gpu,
			.keep_alive = config.embedding.keep_alive,
		});
		embedding_cache = std::make_unique<embedding::PooledEmbeddingCache>(*pool, embedding::EmbeddingCacheOptions{ .clock = options.clock });
		embedder = std::make_unique<embedding::CachedEmbeddingClient>(*ollama, *embedding_cache);
		if (options.check_readiness) embedder->assert_ready();
		if (!registered) {
			pg::Session session(*pool);
			(void)embedding::PgEmbeddingModelRegistry(session).ensure_active(model.model, model.dimension);
		}
		llm = options.llm ? std::move(options.llm) : distill::create_distill_llm(config);
		classifier = classify::create_classifier(config, *llm);
		if (options.check_readiness) llm->assert_ready();
		gate = std::make_unique<distill::LlmPublicCardGate>(*llm, warning_sink);
	}

	void build_services(const RuntimeOptions& options) {
		query_log = query::create_query_log_store(config.query_log, *pool, warning_sink);
		backend = std::make_unique<ApiBackend>(ApiBackendOptions{
			.pool = *pool,
			.embedder = *embedder,
			.public_card_gate = *gate,
			.llm = *llm,
			.classifier = classifier.get(),
			.query_log = query_log.get(),
			.thresholds = { .minimum_poor = config.feedback.minimum_poor, .poor_ratio = config.feedback.poor_ratio },
			.group_cache = { .hot_threshold = config.card_group_cache.hot_threshold, .max_entries = config.card_group_cache.max_entries },
			.build_stale = options.build_stale,
			.service_version = config::resolve_service_version(options.config.environment ? options.config.environment : config::process_environment()),
			.clock = options.clock,
			.warning_sink = warning_sink,
		});
	}

	void build_ingest(const RuntimeOptions& options) {
		//統制語彙の正本は card_categories 表。prompt は置き場所だけを持ち、起動時に表から作る
		std::vector<domain::CardCategory> categories;
		{
			pg::Session session(*pool);
			categories = categories::PgCategoryRepository(session).list();
		}
		std::string prompt = distill::render_distill_prompt(read_distill_prompt(config), categories);
		std::vector<std::string> category_names;
		for (const domain::CardCategory& category : categories) category_names.push_back(category.name);

		//@implements SPEC-GENIUS-ELEGANTIA-ROUTE
		outbox = std::make_unique<elegantia::PgElegantiaOutbox>(*pool, options.clock);
		elegantia_route = elegantia::create_elegantia_route(config, {
			.card_by_id = [this](const std::string& id) { return backend->cards().get(id); },
			.outbox = *outbox,
			.classifier = *classifier,
			.fetch = options.fetch,
			.warning_sink = warning_sink,
		});
		gateway = std::make_unique<services::PgDistillationCardGateway>(*pool, *embedder, backend->cards());
		distillation = std::make_unique<distill::DistillationService>(distill::DistillationServiceOptions{
			.card_gateway = gateway.get(),
			.category_names = std::move(category_names),
			.llm = llm.get(),
			.prompt = std::move(prompt),
			.public_card_gate = gate.get(),
			.saved_card_sink = elegantia_route.get(),
		});
		distiller = std::make_unique<ingest::DistillationServiceDistiller>(*distillation);

		readers = create_readers(config, options.fetch);
		sessions = create_session_status(config, options.fetch, warning_sink);
		if (sessions) {
			ended_session_distiller = std::make_unique<ingest::EndedSessionDistiller>(
				ingest::EndedSessionDistillerOptions{ .inner = *distiller, .sessions = *sessions, .warning_sink = warning_sink });
		}
		//@implements SPEC-GENIUS-ACTIVE-QUESTION-INGEST
		//@implements SPEC-GENIUS-OUTCOME-FOLLOWUP
		post_ingest = std::make_unique<PostIngestPipeline>(PostIngestPipelineOptions{
			.config = config,
			.pool = *pool,
			.embedder = *embedder,
			.classifier = *classifier,
			.llm = *llm,
			.public_card_gate = *gate,
			.backend = *backend,
			.readers = readers,
			.sessions = sessions.get(),
			.query_log = query_log.get(),
			.fetch = options.fetch,
			.clock = options.clock,
			.warning_sink = warning_sink,
		});
		failures = std::make_unique<ingest::PgIngestFailureStore>(*pool, options.clock);
		const std::filesystem::path log_path = std::filesystem::path(config.config_path).parent_path() / "logs" / "ingest.jsonl";
		logger = std::make_unique<ingest::JsonlIngestLogger>(log_path.string(), ingest::JsonlIngestLoggerOptions{ .warning_sink = warning_sink });
		notifier = ingest::create_run_notifier(config, options.fetch, warning_sink, options.concordia_client_token);
		runs = std::make_unique<ingest::PgIngestRunStore>(*pool, ingest::PgIngestRunStoreOptions{ .clock = options.clock });
		state = std::make_unique<ingest::PgIngestStateStore>(*pool, options.clock);
		ingest::DocumentDistiller& document_distiller =
			ended_session_distiller ? static_cast<ingest::DocumentDistiller&>(*ended_session_distiller) : *distiller;
		ingest = std::make_unique<ingest::IngestService>(ingest::IngestServiceDependencies{
			.clock = options.clock,
			.distiller = document_distiller,
			.failures = *failures,
			.logger = *logger,
			.notifier = notifier.get(),
			.completion_hook = post_ingest.get(),
			.elegantia_route = elegantia_route.get(),
			.readers = reader_resolver,
			.runs = *runs,
			.state = *state,
			.warning_sink = warning_sink,
		});
	}
};

GeniusRuntime::GeniusRuntime(RuntimeOptions options) : impl_(std::make_unique<Impl>(std::move(options))) {}
GeniusRuntime::~GeniusRuntime() = default;

const config::LoadedGeniusConfig& GeniusRuntime::config() const { return impl_->config; }
const api::ApiApp& GeniusRuntime::app() const { return *impl_->app; }
const api::ApiServices& GeniusRuntime::services() const { return impl_->services; }
embedding::EmbeddingClient& GeniusRuntime::embedder() { return *impl_->embedder; }
ingest::IngestService& GeniusRuntime::ingest() { return *impl_->ingest; }
portus::DbPool& GeniusRuntime::pool() { return *impl_->pool; }
outcome::OutcomeProposer* GeniusRuntime::outcome_proposer() { return impl_->post_ingest->outcome_proposer(); }
void GeniusRuntime::wait_for_idle() { impl_->ingest->wait_for_idle(); }
std::size_t GeniusRuntime::close_interrupted_runs() { return impl_->ingest->close_interrupted_runs(); }

}
