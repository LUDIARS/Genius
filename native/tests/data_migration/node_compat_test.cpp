// Domain: data-migration
//genius migrate-data を Node 版が作った DB で確かめる (spec/plan/cpp-port-cutover.md の 3 章)
//  元: services-compat.ts の手順を終えた DB に、data-migration-compat.ts が残りの表の行を足したもの (19 の表の全部に行がある)
//  移した先で、検索・重複・一覧・書き出し・改訂と、質問・評価・統計・取り込みの記録などの読み出しが Node 版の答えと同じになること
#include <algorithm>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "api/dto.hpp"
#include "categories/pg_category_repository.hpp"
#include "check.hpp"
#include "commands/migrate_data_command.hpp"
#include "database_url_env.hpp"
#include "elegantia/pg_elegantia_outbox.hpp"
#include "embedding/pg_embedding_cache.hpp"
#include "embedding/pg_model_registry.hpp"
#include "feedback/pg_card_feedback_repository.hpp"
#include "ingest/pg_ingest_failure_store.hpp"
#include "ingest/pg_ingest_run_store.hpp"
#include "ingest/pg_ingest_state_store.hpp"
#include "json/stringify.hpp"
#include "outcome/pg_card_outcome_repository.hpp"
#include "query/pg_query_log_store.hpp"
#include "questions/pg_question_queue_repository.hpp"
#include "readers/cursor.hpp"
#include "seats/pg_seat_repository.hpp"
#include "services/compat_replay.hpp"

using namespace gn;
using namespace gn::test::compat;

namespace {

template <class Items>
Value array_of(const Items& items) {
	Value::Array out;
	for (const auto& item : items) out.push_back(api::to_json(item));
	return Value(std::move(out));
}

void check_same(const std::string& what, const Value& actual, const Value& node, double tolerance = 0) {
	if (!same(actual, node, tolerance)) {
		throw test::Failure(what + "\n  actual " + json::stringify(actual) + "\n  node   " + json::stringify(node));
	}
}

Value number(double value) { return Value(value); }

Value failure_value(const ingest::IngestFailureRecord& record) {
	Value out = Value::object();
	out.set("source", record.source);
	out.set("locator", record.locator);
	out.set("mtimeMs", number(record.mtime_ms));
	out.set("nativeId", to_value(record.native_id));
	out.set("runId", record.run_id);
	out.set("errorKind", record.error_kind);
	out.set("errorMessage", record.error_message);
	out.set("failedAt", to_value(record.failed_at));
	out.set("resolvedAt", to_value(record.resolved_at));
	return out;
}

Value query_log_value(const query::QueryLogRecord& record) {
	Value out = Value::object();
	out.set("id", record.id);
	out.set("text", record.text);
	out.set("domain", to_value(record.domain));
	out.set("visibility", to_value(record.visibility));
	out.set("categories", record.categories ? to_value(*record.categories) : Value());
	out.set("topSimilarity", record.top_similarity ? number(*record.top_similarity) : Value());
	out.set("resultCount", to_value(record.result_count));
	out.set("createdAt", to_value(record.created_at));
	return out;
}

//移した先を開いた枠。中身は 1 度だけ移す
struct Migrated {
	Value steps_json = read_json("GN_SERVICES_COMPAT_JSON");
	Value node = read_json("GN_DATA_MIGRATION_JSON");
	Replay replay{ *steps_json.find("embeddings") };
	Value report;

	Migrated() {
		const char* source = std::getenv("GN_DATA_MIGRATION_DB");
		if (source == nullptr) throw test::Failure("GN_DATA_MIGRATION_DB is not set");
		const test::DatabaseUrl url(replay.schema.url());
		std::ostringstream out;
		std::ostringstream err;
		std::vector<std::string> args;
		args.emplace_back("--from");
		args.emplace_back(source);
		const int code = commands::run_migrate_data_command(args, out, err);
		if (code != 0) throw test::Failure("migrate-data failed: " + err.str());
		GN_CHECK_EQ(err.str(), std::string());
		report = json::parse(out.str());
	}

	const Value& expected(const char* key) const { return *node.find(key); }
};

Migrated& migrated() {
	static Migrated value;
	return value;
}

}

GN_TEST("copies every table and reports the same counts as the Node database") {
	const auto& run = migrated();
	GN_CHECK_EQ(text_at(run.report, "database"), std::string("postgresql"));
	GN_CHECK_EQ(run.report.find("unfinishedRuns")->as_number(), 1.0);
	Value counts = Value::object();
	for (const auto& table : run.report.find("tables")->as_array()) {
		GN_CHECK_EQ(table.find("source")->as_number(), table.find("target")->as_number());
		GN_CHECK(table.find("source")->as_number() > 0);
		counts.set(text_at(table, "table"), *table.find("target"));
	}
	check_same("counts", counts, run.expected("counts"));
}

GN_TEST("answers the same queries, duplicates, lists, exports and revisions as Node after the copy") {
	auto& run = migrated();
	const auto& steps = run.steps_json.find("steps")->as_array();
	const std::set<std::string> writes{ "save", "replace", "patch", "mark" };
	std::size_t first = 0;
	for (std::size_t i = 0; i < steps.size(); ++i) {
		if (writes.contains(text_at(steps[i], "op"))) first = i + 1;
	}
	std::set<std::string> compared;
	for (std::size_t i = first; i < steps.size(); ++i) {
		const std::string op = text_at(steps[i], "op");
		const Value* wanted = steps[i].find("outcome")->find("value");
		if (wanted == nullptr || op == "stats") continue;	//断られる入力は移行と関係が無い。統計は残りの表を足した後のものを下で比べる
		check_same("step " + std::to_string(i + 1) + " " + op, run.replay.run(op, *steps[i].find("args")), *wanted, op == "query" ? 1e-6 : 0);
		compared.insert(op);
	}
	const std::set<std::string> all{ "revisions", "query", "duplicate", "export", "list" };
	GN_CHECK(compared == all);
}

GN_TEST("reads the same categories, statistics, questions and feedback as Node after the copy") {
	auto& run = migrated();
	pg::Session& session = run.replay.session;
	check_same("categories", array_of(categories::PgCategoryRepository(session).list()), run.expected("categories"));
	check_same("stats", api::to_json(run.replay.stats.get()), run.expected("stats"));

	questions::PgQuestionQueueRepository queue(session);
	check_same("questions", array_of(queue.list({ .status = std::nullopt, .limit = 100, .offset = 0 })), run.expected("questions"));
	check_same("discarded questions", array_of(queue.list({ .status = "discarded", .limit = 100, .offset = 0 })), run.expected("discardedQuestions"));

	feedback::PgCardFeedbackRepository feedback(session);
	for (const auto& [card, entries] : run.expected("feedback").members()) check_same("feedback of " + card, array_of(feedback.recent(card)), entries);
	std::vector<std::string> revision_ids;
	for (const auto& revision : run.replay.service.list_revisions("card-007")) revision_ids.push_back(revision.id);
	check_same("revisions recorded at the same time", to_value(revision_ids), run.expected("revisionIds"));
	check_same("outcome", api::to_json(*outcome::PgCardOutcomeRepository(session).get("card-009")), run.expected("outcome"));
	check_same("seat proposals", array_of(seats::PgSeatRepository(session).list_proposals(std::nullopt, 100, 0)), run.expected("proposals"));
}

GN_TEST("reads the same ingest records, outbox, query log and embedding cache as Node after the copy") {
	auto& run = migrated();
	portus::DbPool& pool = *run.replay.pool;
	ingest::PgIngestRunStore runs(pool);
	for (const auto& node : run.expected("runs").as_array()) check_same("run", api::to_json(*runs.get(text_at(node, "id"))), node);
	const auto cursor = ingest::PgIngestStateStore(pool).get("memory");
	check_same("ingest state", json::parse(readers::serialize_reader_cursor(*cursor)), run.expected("state"));

	Value::Array failures;
	for (const auto& record : ingest::PgIngestFailureStore(pool).list_unresolved()) failures.push_back(failure_value(record));
	check_same("ingest failures", Value(std::move(failures)), run.expected("failures"));

	Value::Array outbox;
	for (const auto& row : elegantia::PgElegantiaOutbox(pool).list_pending(100)) {
		Value value = Value::object();
		value.set("cardId", row.card_id);
		value.set("state", row.state);
		value.set("attempts", to_value(row.attempts));
		outbox.push_back(std::move(value));
	}
	check_same("outbox", Value(std::move(outbox)), run.expected("outbox"));

	Value::Array log;
	for (const auto& record : query::PgQueryLogStore(pool).list()) log.push_back(query_log_value(record));
	check_same("query log", Value(std::move(log)), run.expected("queryLog"));

	pg::Session& session = run.replay.session;
	GN_CHECK_EQ(embedding::PgEmbeddingModelRegistry(session).get_active()->model, std::string("sparse"));
	embedding::PgEmbeddingCache cache(session);
	for (const auto& [text, node] : run.expected("cache").members()) {
		Value::Array vector;
		const auto cached = cache.get("sparse", 1024, text);
		for (const double element : *cached) vector.push_back(number(element));
		check_same("cached embedding", Value(std::move(vector)), node);
	}
}

GN_TEST_MAIN()
