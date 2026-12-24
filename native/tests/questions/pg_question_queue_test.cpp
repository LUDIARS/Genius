// Domain: active-questioning
//test/questions/question-queue.test.ts の移植 (PostgreSQL 版、W4b-2)。ケース名は TS の it('…') と同じ
//  HTTP の経路 (question routes) は W5
#include <atomic>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "check.hpp"
#include "pg/values.hpp"
#include "pg_migrated_session.hpp"
#include "questions/pg_question_queue_repository.hpp"
#include "questions/pg_question_repository.hpp"
#include "questions/question_answer_service.hpp"
#include "questions/question_errors.hpp"

using namespace gn::questions;
using gn::distill::DistillCompletionRequest;

namespace {

class ShapingLlm : public gn::distill::DistillLlm {
public:
	std::vector<DistillCompletionRequest> requests;
	int failures_remaining = 0;

	void assert_ready() override {}
	std::string complete(const DistillCompletionRequest& request) override {
		requests.push_back(request);
		if (failures_remaining > 0) {
			failures_remaining -= 1;
			throw std::runtime_error("temporary shaping failure");
		}
		if (request.purpose != gn::distill::DistillPurpose::answer_shaping) throw std::runtime_error("Unexpected purpose");
		return R"({"situation":"The reviewed situation","judgment":"The reviewer's decision","rationale":"Because the reviewer said so","tags":["interview"]})";
	}
};

//書き込みを全部記録する。作ったカードは本当に入れる (question_answers.card_id は外部キーなので、偽物の中だけのカードでは壊れた紐付けを隠す)
class RecordingCards : public QuestionCardPort {
public:
	explicit RecordingCards(gn::pg::Session& session) : session_(session) {}

	std::vector<gn::domain::CreateCardInput> created;
	struct Patched {
		std::string id;
		std::optional<std::optional<std::string>> superseded_by;
		std::string changed_by;
		bool operator==(const Patched&) const = default;
	};
	std::vector<Patched> patched;
	std::map<std::string, gn::domain::CloneCard> stored;
	int create_failures_remaining = 0;
	std::set<std::string> missing_card_ids;

	gn::domain::CloneCard create(const gn::domain::CreateCardInput& input) override {
		if (create_failures_remaining > 0) {
			create_failures_remaining -= 1;
			throw std::runtime_error("temporary card creation failure");
		}
		created.push_back(input);
		session_.execute(
			"INSERT INTO clone_cards(id, domain, visibility, category, situation, judgment, rationale, tags, source_ref, source_tier, confidence,\n"
			"  superseded_by, retired_at, created_at, updated_at)\n"
			"VALUES ('NEWCARD', 'work', 'sensitive', 'review', $1, $2, $3, '[]', $4, 1, 1, NULL, NULL, 1, 1)",
			{ input.situation, input.judgment, input.rationale, input.source_ref });
		gn::domain::CloneCard card;
		static_cast<gn::domain::DistilledCard&>(card) = input;
		card.id = "NEWCARD";
		card.source_ref = input.source_ref;
		card.decided_by = input.decided_by;
		return card;
	}
	std::optional<gn::domain::CloneCard> get(const std::string& id) override {
		const auto found = stored.find(id);
		if (found == stored.end()) return std::nullopt;
		return found->second;
	}
	std::optional<gn::domain::CloneCard> patch(const std::string& id, const gn::domain::CardPatch& patch, const std::string& changed_by) override {
		patched.push_back({ id, patch.superseded_by, changed_by });
		if (missing_card_ids.contains(id)) return std::nullopt;
		gn::domain::CloneCard card;
		card.id = id;
		return card;
	}

private:
	gn::pg::Session& session_;
};

GeneratedQuestion question_input(const std::string& gap_kind = "low-confidence", std::vector<QuestionTarget> targets = { { "card", "CARD1" } }) {
	return GeneratedQuestion{ .question = "Which judgment applies here?", .context = "The corpus disagrees with itself", .category = "review", .domain = "work",
		.visibility = "sensitive", .gap_kind = gap_kind, .targets = std::move(targets) };
}

const std::vector<QuestionTarget> PAIR_TARGETS{ { "card-pair", "CARDA:CARDB" }, { "card-context", "CARDA" }, { "card-context", "CARDB" } };

struct Fixture : gn::test::PgMigratedSession {
	int next_id = 0;
	ShapingLlm llm;
	RecordingCards cards{ session };
	std::vector<std::string> warnings;
	PgQuestionQueueRepository queue{ session };
	QuestionAnswerService answers{ { .cards = cards, .llm = llm, .queue = queue, .warning_sink = [this](const std::string& m) { warnings.push_back(m); } } };

	std::string seed(const std::string& gap_kind = "low-confidence", std::vector<QuestionTarget> targets = { { "card", "CARD1" } }) {
		PgQuestionRepository repository{ session, { [] { return std::int64_t{ 1 }; }, [this] { return "Q" + std::to_string(++next_id); } } };
		return repository.create_open(question_input(gap_kind, std::move(targets)), 10).id;
	}
};

AnswerQuestionInput answer_input(const std::string& id, const std::string& text, std::optional<std::string> winner = std::nullopt) {
	return AnswerQuestionInput{ .question_id = id, .text = text, .answered_via = "ui", .answered_by = std::nullopt, .winner_card_id = std::move(winner) };
}

}

GN_TEST("selects both public and sensitive unasked questions but excludes contradictions") {
	Fixture f;
	int next = 0;
	std::int64_t now = 0;
	PgQuestionRepository repository{ f.session, { [&] { return ++now; }, [&] { return "ID" + std::to_string(++next); } } };
	const auto create = [&](const std::string& visibility, const std::string& gap_kind, const std::string& target) {
		auto in = question_input(gap_kind, { { "card", target } });
		in.question = "Question " + target;
		in.context = "Context";
		in.visibility = visibility;
		return repository.create_open(in, 10);
	};
	const auto public_question = create("public", "low-confidence", "PUBLIC");
	const auto sensitive_question = create("sensitive", "low-confidence", "SENSITIVE");
	create("sensitive", "contradiction", "CONTRADICTION");
	const auto already_asked = create("public", "low-confidence", "ASKED");
	PgQuestionQueueRepository queue{ f.session, { [] { return std::int64_t{ 100 }; }, {} } };
	queue.mark_asked(already_asked.id, "123");

	std::vector<std::string> ids;
	for (const auto& entry : queue.list_unasked(10)) ids.push_back(entry.id);
	GN_CHECK(ids == (std::vector<std::string>{ public_question.id, sensitive_question.id }));
}

GN_TEST("lists open questions with their answers and pair ids") {
	Fixture f;
	f.seed("contradiction", PAIR_TARGETS);
	const auto entries = f.queue.list({ .status = "open", .limit = 50, .offset = 0 });
	GN_CHECK_EQ(entries.size(), std::size_t{ 1 });
	GN_CHECK_EQ(entries[0].gap_kind, std::string("contradiction"));
	GN_CHECK(entries[0].pair_card_ids == (std::optional<std::pair<std::string, std::string>>{ { "CARDA", "CARDB" } }));
	GN_CHECK(entries[0].answers.empty());
	//根拠は記録した順 (v16 の seq)
	GN_CHECK(entries[0].targets == PAIR_TARGETS);
}

GN_TEST("refuses a second transition instead of silently ignoring it") {
	Fixture f;
	const auto id = f.seed();
	f.queue.dismiss(id);
	GN_CHECK_THROWS_WITH(f.queue.dismiss(id), QuestionNotOpenError, "is dismissed, not open");
	GN_CHECK_THROWS_WITH(f.queue.record_answer({ .answered_by = std::nullopt, .question_id = id, .text = "late", .answered_via = "ui" }), QuestionNotOpenError,
		"not open");
	GN_CHECK_EQ(f.queue.get(id)->status, std::string("dismissed"));
}

GN_TEST("stores the answer verbatim and creates a card that points back at it") {
	Fixture f;
	const auto id = f.seed();
	const auto result = f.answers.answer(answer_input(id, "  We always take the reversible option.  "));

	GN_CHECK_EQ(f.cards.created.size(), std::size_t{ 1 });
	const auto& created = f.cards.created[0];
	GN_CHECK_EQ(created.domain, std::string("work"));
	GN_CHECK_EQ(created.visibility, std::string("sensitive"));
	GN_CHECK(created.category == std::optional<std::string>("review"));
	GN_CHECK_EQ(created.confidence, 1.0);
	GN_CHECK_EQ(created.source_ref, "interview:" + id + "#" + result.answer.id);
	GN_CHECK_EQ(created.situation, std::string("The reviewed situation"));
	const std::vector<std::string> expected_tags{ "interview" };
	GN_CHECK(created.tags == expected_tags);
	const auto stored = f.queue.get(id);
	GN_CHECK_EQ(stored->answers.at(0).text, std::string("We always take the reversible option."));
	GN_CHECK(stored->answers.at(0).card_id == std::optional<std::string>("NEWCARD"));
	GN_CHECK_EQ(stored->status, std::string("answered"));
	GN_CHECK(!result.superseded_card_id.has_value());
	GN_CHECK_EQ(result.question.status, std::string("answered"));
}

GN_TEST("keeps a failed answer open and retries it with the same answer id") {
	Fixture f;
	const auto id = f.seed();
	f.llm.failures_remaining = 1;
	GN_CHECK_THROWS_WITH(f.answers.answer(answer_input(id, "Keep the original wording")), std::runtime_error, "temporary shaping failure");

	const auto pending = f.queue.get(id);
	GN_CHECK_EQ(pending->status, std::string("open"));
	GN_CHECK_EQ(pending->answers.size(), std::size_t{ 1 });
	GN_CHECK_EQ(pending->answers[0].text, std::string("Keep the original wording"));
	GN_CHECK(!pending->answers[0].card_id.has_value());
	GN_CHECK_THROWS_WITH(f.answers.answer(answer_input(id, "Replace it silently")), QuestionAnswerPendingError, "waiting for card creation");
	GN_CHECK_THROWS_WITH(f.queue.dismiss(id), QuestionAnswerPendingError, id);

	const auto result = f.answers.answer(answer_input(id, "Keep the original wording"));
	GN_CHECK_EQ(result.answer.id, pending->answers[0].id);
	GN_CHECK(result.answer.card_id == std::optional<std::string>("NEWCARD"));
	GN_CHECK_EQ(f.queue.get(id)->status, std::string("answered"));
	GN_CHECK_EQ(f.queue.get(id)->answers.size(), std::size_t{ 1 });
}

GN_TEST("keeps the saved answer author stable across retries") {
	Fixture f;
	const auto id = f.seed();
	f.llm.failures_remaining = 1;
	auto by_a = answer_input(id, "Keep the attributed answer");
	by_a.answered_via = "discord";
	by_a.answered_by = "user-a";
	auto by_b = by_a;
	by_b.answered_by = "user-b";
	GN_CHECK_THROWS_WITH(f.answers.answer(by_a), std::runtime_error, "temporary shaping failure");
	GN_CHECK_THROWS_WITH(f.answers.answer(by_b), QuestionAnswerPendingError, id);
	const auto result = f.answers.answer(by_a);
	GN_CHECK(result.answer.answered_by == std::optional<std::string>("user-a"));
	GN_CHECK(f.cards.created.at(0).decided_by == std::optional<std::string>("user-a"));
	GN_CHECK_EQ(f.queue.get(id)->answers.size(), std::size_t{ 1 });
}

GN_TEST("reuses the saved answer when card creation fails after shaping") {
	Fixture f;
	f.cards.create_failures_remaining = 1;
	const auto id = f.seed();
	GN_CHECK_THROWS_WITH(f.answers.answer(answer_input(id, "Retry this answer")), std::runtime_error, "temporary card creation failure");
	const auto pending_answer_id = f.queue.get(id)->answers.at(0).id;
	GN_CHECK_EQ(f.queue.get(id)->status, std::string("open"));

	const auto result = f.answers.answer(answer_input(id, "Retry this answer"));
	GN_CHECK_EQ(result.answer.id, pending_answer_id);
	GN_CHECK(result.answer.card_id == std::optional<std::string>("NEWCARD"));
	GN_CHECK_EQ(f.cards.created.size(), std::size_t{ 1 });
}

GN_TEST("supersedes the losing card of a contradiction pair") {
	Fixture f;
	const auto id = f.seed("contradiction", PAIR_TARGETS);
	const auto result = f.answers.answer(answer_input(id, "CARDA is the one we follow.", "CARDA"));
	GN_CHECK(result.superseded_card_id == std::optional<std::string>("CARDB"));
	GN_CHECK(f.cards.patched == (std::vector<RecordingCards::Patched>{ { "CARDB", std::optional<std::string>("NEWCARD"), "ui" } }));
}

GN_TEST("refuses a contradiction answer with no winner or a winner outside the pair") {
	Fixture f;
	const auto id = f.seed("contradiction", { { "card-pair", "CARDA:CARDB" } });
	GN_CHECK_THROWS_WITH(f.answers.answer(answer_input(id, "unsure")), ContradictionWinnerRequiredError, "needs winnerCardId");
	GN_CHECK_THROWS_WITH(f.answers.answer(answer_input(id, "unsure", "CARDZ")), ContradictionWinnerMismatchError, "CARDZ");
	//何も書いていないので、質問はまだ答えられる
	GN_CHECK(f.cards.created.empty());
	GN_CHECK_EQ(f.queue.get(id)->status, std::string("open"));
	GN_CHECK(f.queue.get(id)->answers.empty());
}

GN_TEST("keeps the question retryable when the losing card has disappeared") {
	Fixture f;
	f.cards.missing_card_ids.insert("CARDB");
	const auto id = f.seed("contradiction", { { "card-pair", "CARDA:CARDB" } });
	GN_CHECK_THROWS_WITH(f.answers.answer(answer_input(id, "CARDA wins", "CARDA")), std::runtime_error, "Question supersede target no longer exists: CARDB");
	GN_CHECK_EQ(f.queue.get(id)->status, std::string("open"));
	GN_CHECK(!f.queue.get(id)->answers.at(0).card_id.has_value());
	GN_CHECK_EQ(f.queue.get(id)->answers.at(0).text, std::string("CARDA wins"));
	GN_CHECK(f.warnings.size() == 1 && f.warnings[0].find("no longer exists") != std::string::npos);
}

GN_TEST("replaces the retired target of a curation question") {
	Fixture f;
	gn::domain::CloneCard retired;
	retired.id = "CARD1";
	retired.retired_at = 1;
	f.cards.stored.emplace("CARD1", retired);
	const auto id = f.seed("curation");
	const auto result = f.answers.answer(answer_input(id, "Use this replacement judgment"));
	GN_CHECK(result.superseded_card_id == std::optional<std::string>("CARD1"));
	GN_CHECK(f.cards.patched == (std::vector<RecordingCards::Patched>{ { "CARD1", std::optional<std::string>("NEWCARD"), "ui" } }));
}

//--- C++ 版で足したケース ---

GN_TEST("enforces maxOpen and target de-duplication without writing") {
	Fixture f;
	int next = 0;
	PgQuestionRepository repository{ f.session, { [] { return std::int64_t{ 5 }; }, [&] { return "R" + std::to_string(++next); } } };
	repository.create_open(question_input("low-confidence", { { "card", "CARD1" }, { "card-context", "CTX" } }), 2);
	GN_CHECK(repository.has_target({ "card", " CARD1 " }));
	GN_CHECK(!repository.has_target({ "card-context", "CTX" }));
	GN_CHECK_THROWS_WITH(repository.create_open(question_input("low-confidence", { { "card", "CARD1" } }), 2), QuestionTargetAlreadyAskedError,
		"card:CARD1");
	//card-context は重複してよい
	repository.create_open(question_input("low-confidence", { { "card", "CARD2" }, { "card-context", "CTX" } }), 2);
	GN_CHECK_THROWS_WITH(repository.create_open(question_input("low-confidence", { { "card", "CARD3" } }), 2), QuestionCapacityError, "maxOpen=2");
	GN_CHECK_EQ(repository.open_count(), std::int64_t{ 2 });
	GN_CHECK_THROWS_WITH(repository.create_open(question_input(), 0), std::invalid_argument, "maxOpen must be a positive integer");
	GN_CHECK_EQ(f.session.query("SELECT count(*) FROM question_targets").at(0).at(0).value(), std::string("4"));
}

GN_TEST("does not exceed maxOpen when two connections add at once") {
	Fixture f;
	std::atomic<int> created{ 0 };
	std::atomic<int> refused{ 0 };
	const auto worker = [&](const std::string& prefix) {
		gn::pg::Session session(*f.pool);
		int next = 0;
		PgQuestionRepository repository{ session, { [] { return std::int64_t{ 7 }; }, [&] { return prefix + std::to_string(++next); } } };
		for (int i = 0; i < 3; ++i) {
			try {
				repository.create_open(question_input("low-confidence", { { "card", prefix + "-card-" + std::to_string(i) } }), 3);
				++created;
			} catch (const QuestionCapacityError&) {
				++refused;
			}
		}
	};
	std::thread a(worker, "A");
	std::thread b(worker, "B");
	a.join();
	b.join();
	GN_CHECK_EQ(created.load(), 3);
	GN_CHECK_EQ(refused.load(), 3);
	PgQuestionRepository reader{ f.session };
	GN_CHECK_EQ(reader.open_count(), std::int64_t{ 3 });
}

GN_TEST("rejects a late answer to a discarded question and keeps answered questions from being discarded") {
	Fixture f;
	const auto discarded = f.seed();
	const auto answered = f.seed("low-confidence", { { "card", "CARD2" } });
	f.queue.record_answer({ .answered_by = std::nullopt, .question_id = answered, .text = "saved", .answered_via = "ui" });

	GN_CHECK(f.queue.discard(discarded, "ended-session"));
	GN_CHECK(!f.queue.discard(discarded, "ended-session"));
	GN_CHECK(!f.queue.discard(answered, "ended-session"));
	GN_CHECK(!f.queue.discard("missing", "ended-session"));
	GN_CHECK_THROWS(f.queue.discard(answered, "bored"));

	GN_CHECK_THROWS_WITH(f.answers.answer(answer_input(discarded, "too late")), QuestionDiscardedError, "was discarded (ended-session)");
	GN_CHECK(f.warnings.size() == 1 && f.warnings[0].find("rejected a late ui answer") != std::string::npos);
	//discarded は明示したときだけ一覧に出る
	GN_CHECK_EQ(f.queue.list({ .status = std::nullopt, .limit = 10, .offset = 0 }).size(), std::size_t{ 1 });
	const auto only_discarded = f.queue.list({ .status = "discarded", .limit = 10, .offset = 0 });
	GN_CHECK_EQ(only_discarded.size(), std::size_t{ 1 });
	GN_CHECK(only_discarded[0].discard_reason == std::optional<std::string>("ended-session"));
	GN_CHECK_THROWS(f.queue.list({ .status = "stale", .limit = 10, .offset = 0 }));
}

GN_TEST("tracks Discord delivery and the earliest outstanding question") {
	Fixture f;
	const auto first = f.seed();
	const auto second = f.seed("low-confidence", { { "card", "CARD2" } });
	GN_CHECK(!f.queue.earliest_outstanding_asked_at().has_value());
	f.queue.mark_asked(first, "m-1", 50);
	f.queue.mark_asked(second, "m-2", 40);
	GN_CHECK(f.queue.earliest_outstanding_asked_at() == std::optional<std::int64_t>(40));
	GN_CHECK_EQ(f.queue.find_by_discord_message_id("m-1")->id, first);
	GN_CHECK(!f.queue.find_by_discord_message_id("m-9").has_value());
	GN_CHECK_THROWS_WITH(f.queue.mark_asked("missing", "m-3"), QuestionNotFoundError, "Question not found: missing");
	f.queue.dismiss(second);
	GN_CHECK(f.queue.earliest_outstanding_asked_at() == std::optional<std::int64_t>(50));
}

GN_TEST("refuses to relink a completed answer to another card") {
	Fixture f;
	const auto id = f.seed();
	f.answers.answer(answer_input(id, "done"));
	const auto answer_id = f.queue.get(id)->answers.at(0).id;
	GN_CHECK(f.queue.complete_answer(answer_id, "NEWCARD").card_id == std::optional<std::string>("NEWCARD"));
	GN_CHECK_THROWS_WITH(f.queue.complete_answer(answer_id, "OTHER"), std::runtime_error, "already linked to another card");
	GN_CHECK_THROWS_WITH(f.queue.complete_answer("missing", "NEWCARD"), std::runtime_error, "Question answer not found: missing");
}

GN_TEST_MAIN()
