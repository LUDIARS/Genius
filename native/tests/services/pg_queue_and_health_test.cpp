// Domain: http-api
//質問のキューの service と health の service (TS 版は API のテストの中で通しているので、service だけのケースは C++ 版で足したもの、W4b-4)
#include <string>
#include <vector>

#include "check.hpp"
#include "questions/pg_question_repository.hpp"
#include "questions/question_errors.hpp"
#include "services/card_service_fixture.hpp"
#include "services/health_service.hpp"
#include "services/question_queue_service.hpp"

using namespace gn;
using test::CardServiceFixture;

namespace {

class ShapingLlm final : public distill::DistillLlm {
public:
	void assert_ready() override {}
	std::string complete(const distill::DistillCompletionRequest&) override {
		return R"({"situation":"The reviewed situation","judgment":"The decision","rationale":"Because","tags":["interview"]})";
	}
};

domain::CreateCardInput card_input(const std::string& source_ref) {
	domain::CreateCardInput in;
	in.domain = "work";
	in.visibility = "sensitive";
	in.category = "review";
	in.situation = "When two options are viable";
	in.judgment = "Judgment of " + source_ref;
	in.rationale = "It preserves information";
	in.confidence = 0.9;
	in.source_ref = source_ref;
	in.source_tier = 1;
	return in;
}

class DownEmbedder final : public test::FixedEmbedder {
public:
	void assert_ready() override { throw embedding::EmbeddingError("Ollama is not reachable"); }
};

}

GN_TEST("answers a contradiction through the real card service: the answer becomes a card and the loser is superseded") {
	CardServiceFixture f;
	const auto left = f.service.save_with_embedding(card_input("memory:left.md#1"));
	const auto right = f.service.save_with_embedding(card_input("memory:right.md#1"));
	const auto& [low, high] = std::minmax(left.id, right.id);
	questions::PgQuestionRepository repository(f.session);
	const auto question = repository.create_open({ .question = "Which one?", .context = "They disagree", .category = "review", .domain = "work",
		.visibility = "sensitive", .gap_kind = "contradiction",
		.targets = { { "card-pair", low + ":" + high }, { "card-context", low }, { "card-context", high } } }, 10);
	ShapingLlm llm;
	services::QuestionQueueService queue({ .pool = *f.pool, .cards = f.service, .llm = llm });

	questions::ListQuestionsInput open;
	open.status = "open";
	open.limit = 10;
	GN_CHECK_EQ(queue.list(open).size(), std::size_t{ 1 });
	GN_CHECK(!queue.get("missing"));

	const auto result = queue.answer({ .question_id = question.id, .text = "左を採る", .answered_via = "ui", .answered_by = std::string("neco"), .winner_card_id = left.id });

	GN_CHECK(result.superseded_card_id == right.id);
	const auto created = f.cards.require_by_id(result.card.id);
	GN_CHECK_EQ(created.judgment, std::string("The decision"));
	GN_CHECK(created.decided_by == std::string("neco"));
	GN_CHECK_EQ(created.confidence, 1.0);
	GN_CHECK(f.cards.require_by_id(right.id).superseded_by == created.id);
	GN_CHECK(!f.cards.require_by_id(left.id).superseded_by);
	GN_CHECK_EQ(f.vector_count(), std::int64_t{ 3 });
	GN_CHECK_EQ(queue.get(question.id)->status, std::string("answered"));
	GN_CHECK_THROWS_WITH(queue.dismiss(question.id), questions::QuestionNotOpenError, question.id);
}

GN_TEST("reports readiness with the active card count and turns a missing Ollama into not ok with a warning") {
	CardServiceFixture f;
	const auto stored = f.service.save_with_embedding(card_input("memory:a.md#1"));
	(void)f.service.save_with_embedding(card_input("memory:b.md#1"));
	(void)f.service.patch(stored.id, test::retired_patch(true), "ui");
	services::HealthService healthy(f.service, f.embedder, false);
	GN_CHECK(healthy.get().ok);
	const services::ReadinessStatus expected{ .ok = true, .model = "fixed", .cards = 1, .ollama = true, .build_stale = false };
	GN_CHECK(healthy.ready() == expected);

	std::vector<std::string> warnings;
	DownEmbedder down;
	services::HealthService unhealthy(f.service, down, true, [&](const std::string& message) { warnings.push_back(message); });
	const services::ReadinessStatus broken{ .ok = false, .model = "fixed", .cards = 1, .ollama = false, .build_stale = true };
	GN_CHECK(unhealthy.ready() == broken);
	GN_CHECK(warnings.size() == 1 && warnings[0] == "[health] Ollama unavailable: Ollama is not reachable");
}

GN_TEST("exports every page of public cards in creation order and counts ingest state") {
	CardServiceFixture f;
	std::int64_t now = 0;
	int next = 0;
	cards::PgCardRepository repository(f.session, { .id_factory = [&] { return "card-" + std::to_string(1000 + ++next); }, .clock = [&] { return 1 + (now++) / 3; } });
	std::vector<std::string> expected;
	for (int i = 0; i < 150; ++i) {
		auto in = card_input("memory:many.md#" + std::to_string(i));
		in.visibility = i % 5 == 0 ? "sensitive" : "public";
		const auto created = repository.create(in);
		if (created.visibility == "public") expected.push_back(created.id);
	}
	std::vector<std::string> exported;
	for (const auto& card : f.stats.export_public("review")) exported.push_back(card.id);
	GN_CHECK(exported == expected);
	f.session.execute("INSERT INTO distill_runs(id, source, started_at, finished_at) VALUES ('r1', 'memory', 1, 50), ('r2', 'memory', 60, NULL)");
	f.session.execute("INSERT INTO ingest_failures(source, locator, mtime_ms, run_id, error_kind, error_message, failed_at, resolved_at)\n"
		"VALUES ('memory', 'a.md', 1, 'r1', 'k', 'm', 1, NULL), ('memory', 'b.md', 1, 'r1', 'k', 'm', 1, 2)");
	const auto snapshot = f.stats.get();
	GN_CHECK(snapshot.last_ingest_at == std::int64_t{ 50 });
	GN_CHECK_EQ(snapshot.unresolved_ingest_failures, std::int64_t{ 1 });
	GN_CHECK_EQ(snapshot.total, std::int64_t{ 150 });
}

GN_TEST_MAIN()
