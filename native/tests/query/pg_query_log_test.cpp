// Domain: query-retrieval
//test/query-log.test.ts の移植 (PostgreSQL 版、W4b-4)。ケース名は TS の it('…') と同じ
#include <cmath>
#include <string>
#include <vector>

#include "check.hpp"
#include "domain/validation_error.hpp"
#include "pg/errors.hpp"
#include "pg/values.hpp"
#include "pg_migrated_session.hpp"
#include "query/create_query_log_store.hpp"
#include "query/pg_query_log_store.hpp"
#include "query/query_service.hpp"

using namespace gn;
using query::PgQueryLogStore;
using query::QueryInput;
using query::QueryLogEntry;

namespace {

constexpr std::int64_t DAY_MS = 24LL * 60 * 60 * 1000;

QueryInput input(const std::string& text, std::int64_t k) {
	QueryInput in;
	in.text = text;
	in.k = k;
	return in;
}

QueryLogEntry entry(QueryInput in, std::optional<double> top_similarity, std::int64_t result_count) {
	return { .input = std::move(in), .top_similarity = top_similarity, .result_count = result_count };
}

domain::CloneCard card(const std::string& id) {
	domain::CloneCard c;
	c.id = id;
	c.domain = "work";
	c.visibility = "sensitive";
	c.situation = "synthetic situation";
	c.judgment = "synthetic judgment";
	c.rationale = "synthetic rationale";
	c.confidence = 0.5;
	c.source_ref = "test:" + id;
	c.source_tier = 1;
	c.created_at = 1'000;
	c.updated_at = 1'000;
	return c;
}

class DistancePort final : public query::QueryVectorPort {
public:
	explicit DistancePort(std::vector<double> distances) : distances_(std::move(distances)) {}
	std::vector<query::VectorSearchOptions> searches;
	std::vector<query::VectorCandidate> search(const embedding::Vector&, const query::VectorSearchOptions& options) override {
		searches.push_back(options);
		std::vector<query::VectorCandidate> found;
		for (std::size_t i = 0; i < distances_.size(); ++i) found.push_back({ card("card-" + std::to_string(i)), distances_[i] });
		return found;
	}

private:
	std::vector<double> distances_;
};

class SmallEmbedder final : public embedding::EmbeddingClient {
public:
	int calls = 0;
	const std::string& model() const override { return model_; }
	int dimension() const override { return 2; }
	void assert_ready() override {}
	std::vector<embedding::Vector> embed(std::span<const std::string> texts) override {
		++calls;
		return { texts.size(), embedding::Vector{ 0.1, 0.2 } };
	}

private:
	std::string model_ = "small";
};

void seed_expired_and_fresh(pg::Session& session) {
	const auto insert = [&](const std::string& id, const std::string& text, std::int64_t created_at) {
		pg::Params params;
		params.text(id).text(text).integer(created_at);
		session.execute("INSERT INTO query_log(id, text, result_count, created_at) VALUES ($1, $2, 0, $3)", params.views());
	};
	insert("old", "expired query", clock::now_ms() - 90 * DAY_MS);
	insert("new", "fresh query", clock::now_ms());
}

}

GN_TEST("records the query with filters and enforces the retention window") {
	test::PgMigratedSession db;
	std::int64_t now = 100 * DAY_MS;
	PgQueryLogStore store(*db.pool, { .clock = [&] { return now; }, .id_factory = {} });

	QueryInput filtered = input("how to branch", 8);
	filtered.domain = "work";
	filtered.categories = std::vector<std::string>{ "workflow" };
	store.record(entry(filtered, 0.42, 8));
	now += 5 * DAY_MS;
	store.record(entry(input("recent query", 8), std::nullopt, 0));

	const auto before = store.list();
	GN_CHECK_EQ(before.size(), std::size_t{ 2 });
	GN_CHECK_EQ(before[1].text, std::string("how to branch"));
	GN_CHECK(before[1].domain == std::string("work"));
	GN_CHECK(!before[1].visibility);
	GN_CHECK(before[1].categories == filtered.categories);
	GN_CHECK(before[1].top_similarity == 0.42);
	GN_CHECK_EQ(before[1].result_count, std::int64_t{ 8 });
	GN_CHECK(!before[0].categories && !before[0].top_similarity);

	//30 日より古い 1 件目だけが消える (今は record の時刻 + 5 日 + 26 日)
	now += 26 * DAY_MS;
	GN_CHECK_EQ(store.delete_expired(30), std::int64_t{ 1 });
	const auto after = store.list();
	GN_CHECK(after.size() == 1 && after[0].text == "recent query");
}

GN_TEST("persists the visibility filter through the CHECK-constrained column") {
	test::PgMigratedSession db;
	PgQueryLogStore store(*db.pool);
	QueryInput in = input("sensitive lookup", 4);
	in.visibility = "sensitive";
	store.record(entry(in, 0.9, 4));
	const auto listed = store.list();
	GN_CHECK(listed.at(0).visibility == std::string("sensitive"));
	GN_CHECK(!listed.at(0).domain);
}

GN_TEST("rejects a non-positive retention") {
	test::PgMigratedSession db;
	PgQueryLogStore store(*db.pool);
	GN_CHECK_THROWS_WITH(store.delete_expired(0), std::invalid_argument, "positive integer");
	GN_CHECK_THROWS_WITH(store.delete_expired(9'007'199'254'740'991LL), std::invalid_argument, "positive integer");
}

GN_TEST("rejects a non-positive list limit") {
	test::PgMigratedSession db;
	PgQueryLogStore store(*db.pool);
	GN_CHECK_THROWS_WITH(store.list(-1), std::invalid_argument, "positive integer");
	GN_CHECK_THROWS_WITH(store.list(0), std::invalid_argument, "positive integer");
	GN_CHECK_THROWS_WITH(store.list(1025), std::invalid_argument, "positive integer");
}

GN_TEST("records every query with the top semantic similarity") {
	test::PgMigratedSession db;
	PgQueryLogStore store(*db.pool, { .clock = [] { return std::int64_t{ 1'000 }; }, .id_factory = {} });
	SmallEmbedder embedder;
	DistancePort vectors({ 0.25, 1.0 });
	query::QueryService service({ .embedder = embedder, .vectors = vectors, .query_log = &store });

	const auto result = service.query(input("find the rule", 1));

	GN_CHECK_EQ(result.cards.size(), std::size_t{ 1 });
	const auto logged = store.list();
	GN_CHECK_EQ(logged.size(), std::size_t{ 1 });
	//類似度は混ぜたスコアではなく 1 / (1 + 最小の距離)
	GN_CHECK(logged[0].top_similarity && std::abs(*logged[0].top_similarity - 1 / 1.25) < 1e-10);
	//result_count は k で切り詰めた後の件数
	GN_CHECK_EQ(logged[0].result_count, std::int64_t{ 1 });
}

GN_TEST("records a zero-hit query with a null similarity") {
	test::PgMigratedSession db;
	PgQueryLogStore store(*db.pool);
	SmallEmbedder embedder;
	DistancePort vectors({});
	query::QueryService service({ .embedder = embedder, .vectors = vectors, .query_log = &store });

	(void)service.query(input("nothing matches", 8));

	const auto logged = store.list();
	GN_CHECK(!logged.at(0).top_similarity);
	GN_CHECK_EQ(logged.at(0).result_count, std::int64_t{ 0 });
}

GN_TEST("does not fail the query when recording breaks, but warns") {
	class BrokenLog final : public query::QueryLogPort {
	public:
		void record(const QueryLogEntry&) override { throw std::runtime_error("query_log is gone"); }
	} broken;
	std::vector<std::string> warnings;
	SmallEmbedder embedder;
	DistancePort vectors({ 0.5 });
	query::QueryService service({ .embedder = embedder, .vectors = vectors, .query_log = &broken, .clock = {},
		.warning_sink = [&](const std::string& message) { warnings.push_back(message); } });

	const auto result = service.query(input("still works", 1));

	GN_CHECK_EQ(result.cards.size(), std::size_t{ 1 });
	GN_CHECK_EQ(warnings.size(), std::size_t{ 1 });
	GN_CHECK_EQ(warnings[0], std::string("Query log record failed (std::runtime_error: query_log is gone); the query itself succeeded"));
}

GN_TEST("does not record when the log port is absent") {
	SmallEmbedder embedder;
	DistancePort vectors({ 0.5 });
	query::QueryService service({ .embedder = embedder, .vectors = vectors });
	GN_CHECK_EQ(service.query(input("no log", 1)).cards.size(), std::size_t{ 1 });
}

GN_TEST("enforces the retention window at startup and reports the deletion") {
	test::PgMigratedSession db;
	seed_expired_and_fresh(db.session);
	std::vector<std::string> messages;

	const auto store = query::create_query_log_store({ .enabled = true, .retention_days = 30 }, *db.pool,
		[&](const std::string& message) { messages.push_back(message); });

	GN_CHECK(store != nullptr);
	const auto listed = store->list();
	GN_CHECK(listed.size() == 1 && listed[0].id == "new");
	GN_CHECK_EQ(messages.size(), std::size_t{ 1 });
	GN_CHECK_EQ(messages[0], std::string("[query-log] deleted 1 expired entries"));
}

GN_TEST("still enforces the retention window when logging is disabled, and says so") {
	test::PgMigratedSession db;
	seed_expired_and_fresh(db.session);
	std::vector<std::string> messages;

	GN_CHECK(query::create_query_log_store({ .enabled = false, .retention_days = 30 }, *db.pool,
		[&](const std::string& message) { messages.push_back(message); }) == nullptr);

	const auto listed = PgQueryLogStore(*db.pool).list();
	GN_CHECK(listed.size() == 1 && listed[0].id == "new");
	GN_CHECK_EQ(messages.back(), std::string("[query-log] query logging is disabled (queryLog.enabled is false)"));
}

GN_TEST("rejects values outside the controlled vocabularies") {
	test::PgMigratedSession db;
	const auto insert_question = [&](const std::string& id, const std::string& gap_kind) {
		db.session.execute("INSERT INTO questions(id, question, context, category, domain, visibility, gap_kind, created_at)\n"
			"VALUES ($1, 'q?', 'ctx', 'general', 'work', 'sensitive', $2, 0)", { id, gap_kind });
	};
	insert_question("q-1", "low-confidence");
	GN_CHECK_THROWS_WITH(insert_question("q-2", "not-a-gap"), pg::StatementRejected, "23514");

	const auto insert_target = [&](const std::string& id, const std::string& kind, const std::string& target) {
		db.session.execute("INSERT INTO question_targets(id, question_id, target_kind, target_id) VALUES ($1, 'q-1', $2, $3)", { id, kind, target });
	};
	insert_target("t-1", "card", "card-a");
	//同じ対象は訊き直さない (部分 UNIQUE)
	GN_CHECK_THROWS_WITH(insert_target("t-2", "card", "card-a"), pg::StatementRejected, "23505");
	GN_CHECK_THROWS_WITH(insert_target("t-3", "spreadsheet", "x"), pg::StatementRejected, "23514");

	const auto insert_answer = [&](const std::string& id, const std::string& via) {
		db.session.execute("INSERT INTO question_answers(id, question_id, text, answered_via, created_at) VALUES ($1, 'q-1', 'answer', $2, 0)", { id, via });
	};
	insert_answer("a-1", "ui");
	GN_CHECK_THROWS_WITH(insert_answer("a-2", "email"), pg::StatementRejected, "23514");
}

//--- C++ 版で足したケース ------------------------------------------------------------------------------

GN_TEST("rejects invalid query input before embedding") {
	SmallEmbedder embedder;
	DistancePort vectors({});
	query::QueryService service({ .embedder = embedder, .vectors = vectors });
	GN_CHECK_THROWS_WITH(service.query(input("\xE3\x80\x80 \n", 1)), std::invalid_argument, "Query text must not be empty");
	GN_CHECK_THROWS_WITH(service.query(input("a", 0)), std::invalid_argument, "from 1 through 100");
	GN_CHECK_THROWS_WITH(service.query(input("a", 101)), std::invalid_argument, "from 1 through 100");
	auto in = input("a", 1);
	in.categories = std::vector<std::string>{};
	GN_CHECK_THROWS_WITH(service.query(in), std::invalid_argument, "must not be an empty array");
	in.categories = std::vector<std::string>{ "review", " " };
	GN_CHECK_THROWS_WITH(service.query(in), std::invalid_argument, "must not contain empty values");
	GN_CHECK_EQ(embedder.calls, 0);
	GN_CHECK(service.query_many({}).empty());
}

GN_TEST("embeds a batch once, asks for four times k candidates and refuses an invalid distance") {
	SmallEmbedder embedder;
	DistancePort vectors({ 0.5, 0.1 });
	double now = 0;
	query::QueryService service({ .embedder = embedder, .vectors = vectors, .query_log = nullptr, .clock = [&] { return now += 1.5; } });
	const std::vector<QueryInput> inputs{ input("one", 3), input("two", 100) };
	const auto results = service.query_many(inputs);
	GN_CHECK_EQ(embedder.calls, 1);
	GN_CHECK_EQ(vectors.searches.at(0).limit, std::int64_t{ 12 });
	GN_CHECK_EQ(vectors.searches.at(1).limit, std::int64_t{ 400 });
	GN_CHECK(results.size() == 2 && results[0].cards.at(0).id == "card-1");
	GN_CHECK_EQ(results[0].took_ms, 1.5);
	GN_CHECK_EQ(results[1].took_ms, 3.0);

	DistancePort broken({ -0.1 });
	query::QueryService refusing({ .embedder = embedder, .vectors = broken });
	GN_CHECK_THROWS_WITH(refusing.query(input("x", 1)), std::runtime_error, "invalid distance for card card-0");
}

GN_TEST("writes nothing for a value outside the vocabulary and keeps the query text out of the warning") {
	test::PgMigratedSession db;
	PgQueryLogStore store(*db.pool);
	std::vector<std::string> warnings;
	SmallEmbedder embedder;
	DistancePort vectors({});
	query::QueryService service({ .embedder = embedder, .vectors = vectors, .query_log = &store, .clock = {},
		.warning_sink = [&](const std::string& message) { warnings.push_back(message); } });
	auto in = input("a private question", 1);
	in.domain = "elsewhere";
	(void)service.query(in);
	GN_CHECK(store.list().empty());
	GN_CHECK(warnings.size() == 1 && warnings[0].find("23514") != std::string::npos);
	GN_CHECK(warnings[0].find("private") == std::string::npos);
}

GN_TEST_MAIN()
