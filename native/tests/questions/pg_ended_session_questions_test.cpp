// Domain: session-discard
//終わったセッションの質問の掃除 (test/questions/ended-session-questions.test.ts の sweep の部分、PostgreSQL 版、W4b-3a)
//  遅れて届いた答えを断るケース (UI / Discord) は W4b-2 の pg_question_queue_test と W4b-3b の Discord の中継で見る
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "cards/pg_card_repository.hpp"
#include "check.hpp"
#include "ingest/ingest_fakes.hpp"
#include "pg_migrated_session.hpp"
#include "questions/ended_session_question_sweeper.hpp"
#include "questions/pg_question_queue_repository.hpp"
#include "questions/pg_question_repository.hpp"
#include "questions/question_errors.hpp"

using namespace gn;
using namespace gn::questions;

namespace {

void seed_card(pg::Session& session, const std::string& id, const std::string& source_ref) {
	session.execute(
		"INSERT INTO clone_cards(id, domain, visibility, category, situation, judgment, rationale, tags, source_ref, source_tier, confidence,\n"
		"  superseded_by, retired_at, created_at, updated_at)\n"
		"VALUES ($1, 'work', 'sensitive', 'review', $1 || ' situation', $1 || ' judgment', $1 || ' rationale', '[]', $2, 2, 0.3, NULL, NULL, 1, 1)",
		{ id, source_ref });
}

GeneratedQuestion question_with(std::vector<QuestionTarget> targets) {
	return {
		.question = "この場面ではどう判断しますか?",
		.context = "確信度が低い",
		.category = "review",
		.domain = "work",
		.visibility = "sensitive",
		.gap_kind = "low-confidence",
		.targets = std::move(targets),
	};
}

GeneratedQuestion query_question() {
	return {
		.question = "q", .context = "c", .category = "review", .domain = "work", .visibility = "public",
		.gap_kind = "retrieval-miss", .targets = { { "query_log", "L1" } },
	};
}

//source_ref の locator の頭に session id を埋めたフィクスチャ用の解決器 (/^claude-jsonl:(lictor-[a-z0-9-]+)\//)
class FixtureOrigins final : public sessions::SessionOriginResolver {
public:
	std::optional<std::string> session_id_for_source_ref(const std::string& source_ref) override {
		const std::string prefix = "claude-jsonl:lictor-";
		if (!source_ref.starts_with(prefix)) return std::nullopt;
		const std::size_t slash = source_ref.find('/', prefix.size());
		if (slash == std::string::npos) return std::nullopt;
		return source_ref.substr(std::string("claude-jsonl:").size(), slash - std::string("claude-jsonl:").size());
	}
};

class FixtureSessions final : public sessions::SessionStatusLookup {
public:
	explicit FixtureSessions(std::map<std::string, sessions::SessionEndState> states) : states_(std::move(states)) {}
	std::vector<std::string> lookups;
	sessions::SessionEndState lookup(const std::string& session_id) override {
		lookups.push_back(session_id);
		const auto found = states_.find(session_id);
		return found == states_.end() ? sessions::SessionEndState::unknown("fixture: Concordia unreachable") : found->second;
	}

private:
	std::map<std::string, sessions::SessionEndState> states_;
};

struct Fixture {
	test::PgMigratedSession db;
	int next_question = 0;
	PgQuestionRepository questions{ db.session, { .clock = {}, .id_factory = [this] { return "Q" + std::to_string(++next_question); } } };
	PgQuestionQueueRepository queue{ db.session };
	cards::PgCardRepository cards{ db.session };
	FixtureOrigins origins;
	test::Warnings warnings;

	std::string seed_question(std::vector<QuestionTarget> targets, std::int64_t max_open = 10) {
		return questions.create_open(question_with(std::move(targets)), max_open).id;
	}

	QuestionSweepResult sweep(FixtureSessions& sessions) {
		EndedSessionQuestionSweeper sweeper({
			.list_open = [this](std::int64_t limit, std::int64_t offset) {
				return queue.list({ .status = std::string("open"), .limit = limit, .offset = offset });
			},
			.discard = [this](const std::string& id, const std::string& reason) { return queue.discard(id, reason); },
			.card_by_id = [this](const std::string& id) { return cards.get_by_id(id); },
			.origins = origins,
			.sessions = sessions,
			.warning_sink = warnings.sink(),
		});
		return sweeper.sweep();
	}
};

const sessions::SessionEndState ENDED = sessions::SessionEndState::ended("ended");

}

GN_TEST("discards open questions whose sessions Concordia confirmed as ended and frees maxOpen") {
	Fixture f;
	seed_card(f.db.session, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
	const std::string question_id = f.seed_question({ { "card", "C1" } }, 1);
	GN_CHECK_EQ(f.questions.open_count(), std::int64_t{ 1 });
	GN_CHECK_THROWS_WITH(f.questions.create_open(query_question(), 1), QuestionCapacityError, "");

	FixtureSessions sessions({ { "lictor-ended", ENDED } });
	GN_CHECK(f.sweep(sessions) == (QuestionSweepResult{ .discarded = 1, .unconfirmed = 0 }));

	const auto stored = f.queue.get(question_id);
	GN_CHECK_EQ(stored->status, std::string("discarded"));
	GN_CHECK(stored->discard_reason == std::optional<std::string>("ended-session"));
	GN_CHECK(stored->discarded_at.has_value());
	//discarded は maxOpen に数えない
	GN_CHECK_EQ(f.questions.open_count(), std::int64_t{ 0 });
	(void)f.questions.create_open(query_question(), 1);
	GN_CHECK(f.warnings.any_contains("discarded 1 open question(s) whose sessions have ended"));
}

GN_TEST("keeps the question when Concordia cannot be reached (unknown is never ended)") {
	Fixture f;
	seed_card(f.db.session, "C1", "claude-jsonl:lictor-unreachable/a.jsonl#card-sha256-1");
	const std::string question_id = f.seed_question({ { "card", "C1" } });

	FixtureSessions sessions({});
	GN_CHECK(f.sweep(sessions) == (QuestionSweepResult{ .discarded = 0, .unconfirmed = 1 }));
	GN_CHECK_EQ(f.queue.get(question_id)->status, std::string("open"));
	GN_CHECK(f.warnings.any_contains("Concordia unreachable"));
}

GN_TEST("keeps the question while any evidence card has a live or unidentifiable origin") {
	Fixture f;
	seed_card(f.db.session, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
	seed_card(f.db.session, "C2", "claude-jsonl:lictor-live/b.jsonl#card-sha256-2");
	seed_card(f.db.session, "C3", "memory:notes.md#card-sha256-3");
	const std::string pair = f.seed_question({ { "card-pair", "C1:C2" } });
	const std::string memory = f.seed_question({ { "card", "C3" } });
	const std::string query_only = f.seed_question({ { "query_log", "L1" } });

	FixtureSessions sessions({ { "lictor-ended", ENDED }, { "lictor-live", sessions::SessionEndState::live("active") } });
	const auto result = f.sweep(sessions);

	GN_CHECK_EQ(f.queue.get(pair)->status, std::string("open"));
	GN_CHECK_EQ(f.queue.get(memory)->status, std::string("open"));
	GN_CHECK_EQ(f.queue.get(query_only)->status, std::string("open"));
	//query_log だけの質問はセッション由来でないので数えない
	GN_CHECK(result == (QuestionSweepResult{ .discarded = 0, .unconfirmed = 2 }));
}

GN_TEST("does not discard a question that already has a saved human answer") {
	Fixture f;
	seed_card(f.db.session, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
	const std::string question_id = f.seed_question({ { "card", "C1" } });
	(void)f.queue.record_answer({ .answered_by = std::nullopt, .question_id = question_id, .text = "A にする", .answered_via = "ui" });

	FixtureSessions sessions({ { "lictor-ended", ENDED } });
	const auto result = f.sweep(sessions);

	GN_CHECK_EQ(f.queue.get(question_id)->status, std::string("open"));
	GN_CHECK_EQ(result.discarded, std::int64_t{ 0 });
}

GN_TEST("asks Concordia once per session within a sweep") {
	Fixture f;
	seed_card(f.db.session, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
	seed_card(f.db.session, "C2", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-2");
	(void)f.seed_question({ { "card", "C1" } });
	(void)f.seed_question({ { "card", "C2" } });

	FixtureSessions sessions({ { "lictor-ended", ENDED } });
	(void)f.sweep(sessions);
	GN_CHECK(sessions.lookups == std::vector<std::string>{ "lictor-ended" });
}

GN_TEST("keeps a question whose evidence card cannot be looked up and says why") {
	Fixture f;
	seed_card(f.db.session, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
	const std::string question_id = f.seed_question({ { "card", "C1" } });
	FixtureSessions sessions({ { "lictor-ended", ENDED } });
	EndedSessionQuestionSweeper sweeper({
		.list_open = [&](std::int64_t limit, std::int64_t offset) { return f.queue.list({ .status = std::string("open"), .limit = limit, .offset = offset }); },
		.discard = [&](const std::string& id, const std::string& reason) { return f.queue.discard(id, reason); },
		.card_by_id = [](const std::string&) -> std::optional<domain::CloneCard> { throw std::runtime_error("transcript vanished"); },
		.origins = f.origins,
		.sessions = sessions,
		.warning_sink = f.warnings.sink(),
	});
	GN_CHECK(sweeper.sweep() == (QuestionSweepResult{ .discarded = 0, .unconfirmed = 1 }));
	GN_CHECK_EQ(f.queue.get(question_id)->status, std::string("open"));
	GN_CHECK(f.warnings.any_contains("origin lookup failed: transcript vanished"));
}

GN_TEST("pages through more than one page of open questions") {
	Fixture f;
	seed_card(f.db.session, "C1", "claude-jsonl:lictor-ended/a.jsonl#card-sha256-1");
	for (int i = 0; i < 201; ++i) (void)f.seed_question({ { "card-context", "C1" } }, 1000);
	FixtureSessions sessions({ { "lictor-ended", ENDED } });
	GN_CHECK(f.sweep(sessions) == (QuestionSweepResult{ .discarded = 201, .unconfirmed = 0 }));
}

GN_TEST_MAIN()
