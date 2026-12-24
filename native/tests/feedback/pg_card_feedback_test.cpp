// Domain: cli-and-eval
//test/card-feedback.test.ts の CardFeedbackService の移植 (PostgreSQL 版、W4b-1)。ケース名は TS の it('…') と同じ
//  規則 (archive policy) の部分は card_feedback_test.cpp
#include <atomic>
#include <string>
#include <thread>

#include "cards/card_discarded_error.hpp"
#include "cards/card_not_found_error.hpp"
#include "cards/pg_card_repository.hpp"
#include "cards/pg_card_revision_repository.hpp"
#include "check.hpp"
#include "domain/validation_error.hpp"
#include "feedback/card_feedback_not_allowed_error.hpp"
#include "feedback/card_feedback_service.hpp"
#include "feedback/pg_card_feedback_repository.hpp"
#include "pg_migrated_session.hpp"

using gn::domain::CardFeedbackSummary;
using gn::domain::CreateCardInput;
using gn::domain::RecordCardFeedbackInput;

namespace {

CreateCardInput input(const std::string& source_ref = "memory:fixture.md#feedback") {
	CreateCardInput in;
	in.domain = "work";
	in.visibility = "public";
	in.situation = "A retrieved card has to be judged after use";
	in.judgment = "Report the outcome so bad cards stop being selected";
	in.rationale = "Only the caller knows whether the judgment worked";
	in.tags = { "feedback" };
	in.confidence = 0.9;
	in.source_ref = source_ref;
	in.source_tier = 1;
	return in;
}

RecordCardFeedbackInput rated(const std::string& rating) {
	RecordCardFeedbackInput in;
	in.rating = rating;
	return in;
}

gn::domain::CardPatch retire(bool retired) {
	gn::domain::CardPatch patch;
	patch.retired = retired;
	return patch;
}

struct Fixture : gn::test::PgMigratedSession {
	int id = 0;
	std::int64_t now = 1'000;
	gn::cards::PgCardRepository cards{ session, { [this] { return "card-" + std::to_string(++id); }, [this] { return ++now; } } };
	gn::feedback::PgCardFeedbackRepository feedback{ session, { [this] { return "feedback-" + std::to_string(++id); }, [this] { return ++now; } } };
	gn::cards::PgCardRevisionRepository revisions{ session };
	gn::feedback::CardFeedbackService service{ session, cards, feedback, revisions };
};

}

GN_TEST("counts every rating in the summary") {
	Fixture f;
	const auto card = f.cards.create(input());
	f.service.record(card.id, rated("great"));
	f.service.record(card.id, rated("good"));
	f.service.record(card.id, rated("not-in-case"));
	GN_CHECK(f.service.summary(card.id) == (CardFeedbackSummary{ 1, 1, 0, 1 }));
}

GN_TEST("archives a card once poor passes the threshold and takes it out of the active set") {
	Fixture f;
	const auto card = f.cards.create(input());
	GN_CHECK(!f.service.record(card.id, rated("poor")).archived);
	GN_CHECK(!f.service.record(card.id, rated("poor")).archived);
	const auto third = f.service.record(card.id, rated("poor"));
	GN_CHECK(third.archived);
	GN_CHECK(f.cards.get_by_id(card.id)->retired_at.has_value());
	GN_CHECK_EQ(f.cards.count(), std::int64_t{ 0 });
	const auto revisions = f.revisions.list_by_card(card.id);
	GN_CHECK_EQ(revisions.size(), std::size_t{ 1 });
	GN_CHECK(revisions[0].changed_fields == (std::vector<std::string>{ "retired_at", "retired_reason" }));
	GN_CHECK_EQ(revisions[0].changed_by, std::string("api"));
}

GN_TEST("does not archive a card that is mostly praised") {
	Fixture f;
	const auto card = f.cards.create(input());
	for (const char* rating : { "great", "great", "good", "good", "good", "good" }) f.service.record(card.id, rated(rating));
	GN_CHECK(!f.service.record(card.id, rated("poor")).archived);
	GN_CHECK(!f.cards.get_by_id(card.id)->retired_at.has_value());
}

GN_TEST("never archives on not-in-case") {
	Fixture f;
	const auto card = f.cards.create(input());
	for (int i = 0; i < 20; ++i) GN_CHECK(!f.service.record(card.id, rated("not-in-case")).archived);
	GN_CHECK(!f.cards.get_by_id(card.id)->retired_at.has_value());
}

GN_TEST("does not re-archive from feedback that predates a manual un-retire") {
	Fixture f;
	const auto card = f.cards.create(input());
	f.service.record(card.id, rated("poor"));
	f.service.record(card.id, rated("poor"));
	GN_CHECK(f.service.record(card.id, rated("poor")).archived);

	//人が戻す (CardService.patch と同じ 2 手: 退役の解除 + 抑止時刻の更新)
	f.cards.update(card.id, retire(false));
	f.cards.clear_feedback_archive(card.id);

	const auto after = f.service.record(card.id, rated("poor"));
	GN_CHECK(!after.archived);
	GN_CHECK(!f.cards.get_by_id(card.id)->retired_at.has_value());
	GN_CHECK_EQ(after.summary.poor, std::int64_t{ 4 });
}

GN_TEST("counts feedback recorded in the same millisecond after un-retire") {
	Fixture f;
	const std::int64_t fixed_now = 5'000;
	int same_id = 0;
	gn::cards::PgCardRepository cards{ f.session, { [&] { return "same-ms-card-" + std::to_string(++same_id); }, [&] { return fixed_now; } } };
	gn::feedback::PgCardFeedbackRepository feedback{ f.session, { [&] { return "same-ms-feedback-" + std::to_string(++same_id); }, [&] { return fixed_now; } } };
	gn::feedback::CardFeedbackService service{ f.session, cards, feedback, f.revisions };
	const auto card = cards.create(input("memory:fixture.md#same-ms"));
	for (int i = 0; i < 3; ++i) service.record(card.id, rated("poor"));
	cards.update(card.id, retire(false));
	cards.clear_feedback_archive(card.id);

	GN_CHECK(!service.record(card.id, rated("poor")).archived);
	GN_CHECK(!service.record(card.id, rated("poor")).archived);
	GN_CHECK(service.record(card.id, rated("poor")).archived);
}

GN_TEST("keeps a human retirement timestamp instead of overwriting it") {
	Fixture f;
	const auto card = f.cards.create(input());
	const auto retired = f.cards.update(card.id, retire(true));
	for (int i = 0; i < 3; ++i) f.service.record(card.id, rated("poor"));
	GN_CHECK(f.cards.get_by_id(card.id)->retired_at == retired.retired_at);
}

GN_TEST("rejects feedback for an unknown card") {
	Fixture f;
	GN_CHECK_THROWS_WITH(f.service.record("missing", rated("poor")), gn::cards::CardNotFoundError, "Card not found: missing");
}

GN_TEST("rejects public-only callers that send a sensitive card id") {
	Fixture f;
	auto in = input("memory:f.md#s");
	in.visibility = "sensitive";
	const auto card = f.cards.create(in);
	GN_CHECK_THROWS_WITH(f.service.record(card.id, rated("poor"), { .public_only = true }), gn::feedback::CardFeedbackNotAllowedError,
		"Card is not visible to this caller: ");
	GN_CHECK(f.service.summary(card.id) == CardFeedbackSummary{});
}

GN_TEST("reads several cards' summaries in one query") {
	Fixture f;
	const auto first = f.cards.create(input());
	const auto second = f.cards.create(input("memory:fixture.md#second"));
	f.service.record(first.id, rated("great"));
	f.service.record(second.id, rated("poor"));
	const auto summaries = f.service.summaries({ first.id, second.id, "missing" });
	GN_CHECK_EQ(summaries.size(), std::size_t{ 2 });
	GN_CHECK_EQ(summaries.at(first.id).great, std::int64_t{ 1 });
	GN_CHECK_EQ(summaries.at(second.id).poor, std::int64_t{ 1 });
	GN_CHECK(f.service.summaries({}).empty());
}

GN_TEST("rejects a rating outside the controlled vocabulary") {
	Fixture f;
	const auto card = f.cards.create(input());
	GN_CHECK_THROWS_WITH(f.service.record(card.id, rated("terrible")), gn::domain::ValidationError, "terrible");
	GN_CHECK(f.service.summary(card.id) == CardFeedbackSummary{});
}

//--- C++ 版で足したケース ---

GN_TEST("refuses feedback for a discarded card without writing") {
	Fixture f;
	const auto card = f.cards.create(input());
	f.session.execute("UPDATE clone_cards SET discarded_at = 2000, discard_reason = 'ended-session' WHERE id = $1", { card.id });
	GN_CHECK_THROWS_WITH(f.service.record(card.id, rated("poor")), gn::cards::CardDiscardedError, card.id);
	GN_CHECK(f.service.summary(card.id) == CardFeedbackSummary{});
}

GN_TEST("lists recent feedback newest first, keeping insertion order inside one millisecond") {
	Fixture f;
	const auto card = f.cards.create(input());
	auto first = rated("great");
	first.note = "first";
	first.source = "mcp";
	first.query_id = "q-1";
	const auto entry = f.service.record(card.id, first).entry;
	f.service.record(card.id, rated("good"));
	f.service.record(card.id, rated("poor"));
	const auto recent = f.service.recent(card.id, 2);
	GN_CHECK_EQ(recent.size(), std::size_t{ 2 });
	GN_CHECK_EQ(recent[0].rating, std::string("poor"));
	GN_CHECK_EQ(recent[1].rating, std::string("good"));
	const auto all = f.service.recent(card.id);
	GN_CHECK(all.back() == entry);
	GN_CHECK_THROWS_WITH(f.service.recent(card.id, 0), std::invalid_argument, "card feedback list limit must be a positive integer");
	GN_CHECK_THROWS_WITH(f.service.recent("missing"), gn::cards::CardNotFoundError, "missing");
}

GN_TEST("orders same-millisecond rows by insertion with the v15 seq") {
	Fixture f;
	const auto card = f.cards.create(input());
	//同じ created_at の行を直に入れる (record は時刻を必ず進めるので、ここでは表の並びの規則だけを見る)
	for (const char* id : { "fb-b", "fb-a", "fb-c" }) {
		f.session.execute("INSERT INTO card_feedback(id, card_id, rating, created_at) VALUES ($1, $2, 'good', 7000)", { id, card.id });
	}
	const auto recent = f.feedback.recent(card.id);
	GN_CHECK_EQ(recent.size(), std::size_t{ 3 });
	GN_CHECK_EQ(recent[0].id, std::string("fb-c"));
	GN_CHECK_EQ(recent[1].id, std::string("fb-a"));
	GN_CHECK_EQ(recent[2].id, std::string("fb-b"));
}

GN_TEST("reports whether a card was archived by feedback") {
	Fixture f;
	const auto card = f.cards.create(input());
	GN_CHECK(!f.service.is_archived_by_feedback(card.id));
	for (int i = 0; i < 3; ++i) f.service.record(card.id, rated("poor"));
	GN_CHECK(f.service.is_archived_by_feedback(card.id));
	GN_CHECK_THROWS_WITH(f.service.is_archived_by_feedback("missing"), gn::cards::CardNotFoundError, "missing");
}

GN_TEST("serializes concurrent feedback on one card so exactly one archive is recorded") {
	Fixture f;
	const auto card = f.cards.create(input());
	f.service.record(card.id, rated("poor"));
	f.service.record(card.id, rated("poor"));
	//別々の接続から 3 件目と 4 件目を同時に送る。FOR UPDATE で並ぶので、アーカイブは 1 回だけ
	std::atomic<int> archived{ 0 };
	std::atomic<int> next_id{ 0 };
	const auto worker = [&] {
		gn::pg::Session session(*f.pool);
		gn::cards::PgCardRepository cards{ session, { [&] { return "unused-" + std::to_string(++next_id); }, [] { return std::int64_t{ 9'000 }; } } };
		gn::feedback::PgCardFeedbackRepository feedback{ session, { [&] { return "parallel-" + std::to_string(++next_id); }, [] { return std::int64_t{ 9'000 }; } } };
		gn::cards::PgCardRevisionRepository revisions{ session };
		gn::feedback::CardFeedbackService service{ session, cards, feedback, revisions };
		if (service.record(card.id, rated("poor")).archived) ++archived;
	};
	std::thread a(worker);
	std::thread b(worker);
	a.join();
	b.join();
	GN_CHECK_EQ(archived.load(), 1);
	GN_CHECK_EQ(f.revisions.list_by_card(card.id).size(), std::size_t{ 1 });
	GN_CHECK_EQ(f.feedback.summary(card.id).poor, std::int64_t{ 4 });
}

GN_TEST_MAIN()
