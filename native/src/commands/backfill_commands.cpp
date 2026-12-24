// Domain: cli-and-eval
//DB と backend を直接使う埋め戻し: reembed・categorize
#include "cards/pg_card_repository.hpp"
#include "categories/pg_category_repository.hpp"
#include "classify/create_classifier.hpp"
#include "commands/cli_commands.hpp"
#include "commands/parse_args.hpp"
#include "embedding/ollama_client.hpp"
#include "embedding/pg_embedding_cache.hpp"
#include "embedding/pg_model_registry.hpp"
#include "embedding/pg_reembed.hpp"
#include "embedding/pg_vector_store.hpp"
#include "pg/session.hpp"
#include "services/categorize_backfill.hpp"
#include "text/js_string.hpp"

namespace gn::commands {

using json::Value;

int run_reembed_command(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args, { { "model" } }, false);
	const std::string model = text::js_trim(parsed.value("model").value_or(""));
	if (model.empty()) throw UsageError("reembed requires --model <name>");
	const auto pool = context.open_database();
	const config::EmbeddingConfig& settings = context.config.embedding;
	embedding::OllamaEmbeddingClient client(embedding::OllamaEmbeddingClientOptions{
		.base_url = settings.base_url,
		.model = model,
		.dimension = settings.dim,
		.fetch = context.fetch,
		.timeout_ms = std::nullopt,
		.num_gpu = settings.num_gpu,
		.keep_alive = settings.keep_alive,
	});
	pg::Session session(*pool);
	cards::PgCardRepository cards(session);
	embedding::PgEmbeddingCache cache(session, { .clock = context.clock });
	embedding::PgEmbeddingModelRegistry models(session);
	embedding::PgVectorStore vectors(session, settings.dim);
	const embedding::ReembedResult result = embedding::PgReembedService(session, cards, cache, client, models, vectors).run();
	Value out = Value::object();
	out.set("model", result.model);
	out.set("dimension", result.dimension);
	out.set("cardsReembedded", static_cast<double>(result.cards_reembedded));
	context.print(out);
	return 0;
}

int run_categorize_command(Args args, const CliContext& context) {
	const ParsedArgs parsed = parse_args(args, { { "missing", false } }, false);
	if (!parsed.flag("missing")) throw UsageError("categorize requires --missing (only the backfill mode exists)");
	const auto pool = context.open_database();
	const auto llm = context.make_llm();
	llm->assert_ready();
	const auto classifier = classify::create_classifier(context.config, *llm);
	std::vector<domain::CardCategory> categories;
	{
		pg::Session session(*pool);
		categories = categories::PgCategoryRepository(session).list();
	}
	const services::CategorizeBackfillResult result = services::CategorizeBackfillService({
		.categories = std::move(categories),
		.classifier = *classifier,
		.pool = *pool,
		.write_stdout = context.write_stdout,
	}).run();
	Value out = Value::object();
	out.set("scanned", static_cast<double>(result.scanned));
	out.set("categorized", static_cast<double>(result.categorized));
	out.set("failed", static_cast<double>(result.failed));
	context.print(out);
	//一部の失敗は件数で報告済みなので 0。全部の失敗は backend の側の故障なので 1
	return result.scanned > 0 && result.failed == result.scanned ? 1 : 0;
}

}
