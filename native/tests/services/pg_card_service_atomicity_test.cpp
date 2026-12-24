// Domain: cards-store
//test/services/card-service-atomicity.test.ts の移植 (PostgreSQL 版、W4b-4)。ケース名は TS の it('…') と同じ
#include <atomic>
#include <barrier>
#include <exception>
#include <string>
#include <thread>
#include <vector>

#include "cards/pg_card_revision_repository.hpp"
#include "check.hpp"
#include "domain/validation_error.hpp"
#include "feedback/card_feedback_service.hpp"
#include "services/card_promotion_rejected_error.hpp"
#include "services/card_service_fixture.hpp"

using namespace gn;
using test::CardServiceFixture;

namespace {

domain::CreateCardInput card(const std::string& source_ref, const std::string& judgment = "Prefer the reversible option") {
	domain::CreateCardInput in;
	in.domain = "work";
	in.visibility = "sensitive";
	in.situation = "When two options are viable";
	in.judgment = judgment;
	in.rationale = "It preserves information";
	in.tags = { "fixture" };
	in.confidence = 0.9;
	in.source_ref = source_ref;
	in.source_tier = 1;
	return in;
}

//2 つの呼び出しが両方とも埋め込みまで来るのを待ってから返す (最初の「もうあるか」の確認はどちらも空振りしている)
class BarrierEmbedder final : public test::FixedEmbedder {
public:
	std::vector<embedding::Vector> embed(std::span<const std::string> texts) override {
		barrier_.arrive_and_wait();
		return FixedEmbedder::embed(texts);
	}

private:
	std::barrier<> barrier_{ 2 };
};

class FailingEmbedder final : public test::FixedEmbedder {
public:
	bool fail = false;
	std::vector<embedding::Vector> embed(std::span<const std::string> texts) override {
		if (fail) throw embedding::EmbeddingError("embedding backend is down");
		return FixedEmbedder::embed(texts);
	}
};

class SensitiveGate final : public distill::PublicCardGate {
public:
	int calls = 0;
	domain::DistilledCard check(const domain::DistilledCard& input) override {
		++calls;
		auto out = input;
		out.visibility = "sensitive";
		return out;
	}
};

cards::CardCountOptions with_superseded() {
	cards::CardCountOptions options;
	options.include_superseded = true;
	return options;
}

}

GN_TEST("deduplicates concurrent writes by sourceRef") {
	CardServiceFixture f;
	BarrierEmbedder embedder;
	services::CardService service({ .pool = *f.pool, .embedder = embedder, .public_card_gate = f.gate });
	const auto input = card("memory:concurrent.md#card-001");

	std::vector<std::string> ids(2);
	std::vector<std::exception_ptr> errors(2);
	{
		std::vector<std::jthread> threads;
		for (std::size_t i = 0; i < 2; ++i) {
			threads.emplace_back([&, i] {
				try {
					ids[i] = service.save_with_embedding(input).id;
				} catch (...) {
					errors[i] = std::current_exception();
				}
			});
		}
	}
	for (const auto& error : errors) {
		if (error) std::rethrow_exception(error);
	}

	GN_CHECK_EQ(ids[0], ids[1]);
	GN_CHECK_EQ(f.cards.count(with_superseded()), std::int64_t{ 1 });
	GN_CHECK_EQ(f.vector_count(), std::int64_t{ 1 });
}

GN_TEST("rolls back a replacement when the old card is already superseded") {
	CardServiceFixture f;
	const auto old = f.service.save_with_embedding(card("memory:old.md#card-001"));
	const auto first_replacement = f.service.save_with_embedding(card("memory:first.md#card-001", "First replacement"));
	f.service.mark_superseded(old.id, first_replacement.id);

	GN_CHECK_THROWS_WITH(f.service.replace_checked_with_embedding(card("memory:conflict.md#card-001", "Conflicting replacement"), old.id),
		std::runtime_error, "already superseded");

	GN_CHECK_EQ(f.cards.count(with_superseded()), std::int64_t{ 2 });
	cards::CardListFilters filters;
	filters.include_superseded = true;
	for (const auto& stored : f.cards.list(filters)) GN_CHECK(stored.source_ref != "memory:conflict.md#card-001");
	GN_CHECK_EQ(f.vector_count(), std::int64_t{ 2 });
}

GN_TEST("treats a retry that rediscovers its own sourceRef as an idempotent no-op") {
	CardServiceFixture f;
	const auto input = card("memory:retry.md#card-001");
	const auto first = f.service.save_with_embedding(input);

	const auto retried = f.service.replace_checked_with_embedding(input, first.id);

	GN_CHECK_EQ(retried.id, first.id);
	GN_CHECK(!f.cards.require_by_id(first.id).superseded_by);
	GN_CHECK_EQ(f.cards.count(with_superseded()), std::int64_t{ 1 });
}

//--- C++ 版で足したケース ------------------------------------------------------------------------------

GN_TEST("links the old card to an existing replacement and replaces atomically otherwise") {
	CardServiceFixture f;
	const auto old = f.service.save_with_embedding(card("memory:old.md#1"));
	const auto replacement = f.service.replace_checked_with_embedding(card("memory:new.md#1", "Replacement"), old.id);
	GN_CHECK(f.cards.require_by_id(old.id).superseded_by == replacement.id);
	GN_CHECK_EQ(f.vector_count(), std::int64_t{ 2 });

	const auto other = f.service.save_with_embedding(card("memory:other.md#1"));
	GN_CHECK_EQ(f.service.replace_checked_with_embedding(card("memory:new.md#1", "Replacement"), other.id).id, replacement.id);
	GN_CHECK(f.cards.require_by_id(other.id).superseded_by == replacement.id);

	const auto chain = f.service.supersede_chain(replacement.id);
	GN_CHECK(chain && chain->supersedes.size() == 2 && chain->superseded_by.empty());
	GN_CHECK(!f.service.supersede_chain("missing"));
	GN_CHECK_THROWS_WITH(f.service.mark_superseded(replacement.id, "missing"), std::runtime_error, "Replacement card not found: missing");
	GN_CHECK_THROWS_WITH(f.service.mark_superseded("missing", replacement.id), std::runtime_error, "Card not found: missing");
}

GN_TEST("writes neither the card nor the vector when the embedder fails") {
	CardServiceFixture f;
	FailingEmbedder embedder;
	services::CardService service({ .pool = *f.pool, .embedder = embedder, .public_card_gate = f.gate });
	const auto stored = service.save_with_embedding(card("memory:a.md#1"));
	embedder.fail = true;
	GN_CHECK_THROWS_WITH(service.save_with_embedding(card("memory:b.md#1")), embedding::EmbeddingError, "backend is down");
	domain::CardPatch patch;
	patch.judgment = "Changed";
	GN_CHECK_THROWS_WITH(service.patch(stored.id, patch, "ui"), embedding::EmbeddingError, "backend is down");
	GN_CHECK_EQ(f.cards.require_by_id(stored.id).judgment, stored.judgment);
	GN_CHECK_EQ(f.cards.count(with_superseded()), std::int64_t{ 1 });
	GN_CHECK_EQ(f.vector_count(), std::int64_t{ 1 });
}

GN_TEST("rejects a promotion the public gate refuses and never asks the gate about a demotion") {
	CardServiceFixture f;
	SensitiveGate gate;
	services::CardService service({ .pool = *f.pool, .embedder = f.embedder, .public_card_gate = gate });
	const auto sensitive = f.service.save_with_embedding(card("memory:s.md#1"));
	domain::CardPatch promote;
	promote.visibility = "public";
	GN_CHECK_THROWS_WITH(service.patch(sensitive.id, promote, "ui"), services::CardPromotionRejectedError,
		"Card " + sensitive.id + " cannot be promoted to public: the sensitive check rejected it");
	GN_CHECK_EQ(f.cards.require_by_id(sensitive.id).visibility, std::string("sensitive"));
	GN_CHECK(f.service.list_revisions(sensitive.id).empty());

	//素通しの gate なら昇格でき、降格は gate を通さない
	GN_CHECK_EQ(f.service.patch(sensitive.id, promote, "ui")->visibility, std::string("public"));
	domain::CardPatch demote;
	demote.visibility = "sensitive";
	gate.calls = 0;
	GN_CHECK_EQ(service.patch(sensitive.id, demote, "api")->visibility, std::string("sensitive"));
	GN_CHECK_EQ(gate.calls, 0);
	GN_CHECK(!service.patch("missing", demote, "api"));

	//public のまま本文を変えて確認が sensitive と言ったら、昇格ではないので sensitive に落として保存する
	(void)f.service.patch(sensitive.id, promote, "ui");
	domain::CardPatch edit;
	edit.judgment = "Mentions a private name";
	const auto edited = service.patch(sensitive.id, edit, "ui");
	GN_CHECK_EQ(edited->visibility, std::string("sensitive"));
	GN_CHECK_EQ(edited->judgment, std::string("Mentions a private name"));
}

GN_TEST("records a revision only for the tracked columns") {
	CardServiceFixture f;
	const auto stored = f.service.save_with_embedding(card("memory:r.md#1"));
	domain::CardPatch text_only;
	text_only.judgment = "Another judgment";
	(void)f.service.patch(stored.id, text_only, "ui");
	GN_CHECK(f.service.list_revisions(stored.id).empty());
	domain::CardPatch both;
	both.category = std::optional<std::string>("review");
	both.tags = std::vector<std::string>{ "x" };
	(void)f.service.patch(stored.id, both, "api");
	const std::vector<std::string> expected{ "category", "tags" };
	const auto revisions = f.service.list_revisions(stored.id);
	GN_CHECK(revisions.size() == 1 && revisions[0].changed_fields == expected);
}

GN_TEST("clears the feedback archive when a human reactivates the card") {
	CardServiceFixture f;
	const auto stored = f.service.save_with_embedding(card("memory:f.md#1"));
	feedback::PgCardFeedbackRepository rows(f.session);
	cards::PgCardRevisionRepository revisions(f.session);
	feedback::CardFeedbackService feedback(f.session, f.cards, rows, revisions);
	domain::RecordCardFeedbackInput poor;
	poor.rating = "poor";
	for (int i = 0; i < 3; ++i) (void)feedback.record(stored.id, poor);
	GN_CHECK(f.cards.is_archived_by_feedback(stored.id));

	(void)f.service.patch(stored.id, test::retired_patch(false), "ui");

	GN_CHECK(!f.cards.is_archived_by_feedback(stored.id));
	//解く前の poor は数えないので、次の 1 件では落ちない
	GN_CHECK(!feedback.record(stored.id, poor).archived);
}

GN_TEST("serves a hot card group from the cache and drops it after any write") {
	CardServiceFixture f;
	const auto stored = f.service.save_with_embedding(card("memory:g.md#1"));
	for (int i = 0; i < 3; ++i) GN_CHECK_EQ(f.service.list({}).size(), std::size_t{ 1 });
	//別の接続が書いても、次の参照は新しい一覧を返す
	domain::CardPatch patch;
	patch.confidence = 0.1;
	(void)f.cards.update(stored.id, patch);
	const auto listed = f.service.list({});
	GN_CHECK(listed.size() == 1 && listed[0].confidence == 0.1);
	(void)f.service.save_with_embedding(card("memory:g.md#2"));
	GN_CHECK_EQ(f.service.list({}).size(), std::size_t{ 2 });
	GN_CHECK_EQ(f.service.count(), std::int64_t{ 2 });
}

GN_TEST("creates a manual card with a generated sourceRef and Tier 1 by default") {
	CardServiceFixture f;
	services::ManualCardInput input;
	static_cast<domain::DistilledCard&>(input) = card("unused");
	const auto created = f.service.create_manual(input);
	GN_CHECK(created.source_ref.starts_with("manual:") && created.source_ref.size() == 7 + 26);
	GN_CHECK_EQ(created.source_tier, 1);
	input.source_ref = "manual:mine";
	input.source_tier = 2;
	GN_CHECK_EQ(f.service.create_manual(input).source_ref, std::string("manual:mine"));
	GN_CHECK_EQ(f.service.create_manual(input).source_tier, 2);
	GN_CHECK_EQ(f.service.count(), std::int64_t{ 2 });
}

GN_TEST("replaces cards while feedback archives them without a deadlock") {
	CardServiceFixture f;
	constexpr int ROUNDS = 20;
	std::vector<std::string> ids;
	for (int i = 0; i < ROUNDS; ++i) ids.push_back(f.service.save_with_embedding(card("memory:d.md#" + std::to_string(i))).id);
	std::exception_ptr replace_error;
	std::exception_ptr feedback_error;
	std::barrier start(2);
	{
		const std::jthread replacing([&] {
			try {
				for (int i = 0; i < ROUNDS; ++i) {
					start.arrive_and_wait();
					(void)f.service.replace_checked_with_embedding(card("memory:e.md#" + std::to_string(i), "Replacement"), ids[static_cast<std::size_t>(i)]);
				}
			} catch (...) {
				replace_error = std::current_exception();
				start.arrive_and_drop();
			}
		});
		const std::jthread rating([&] {
			try {
				pg::Session session(*f.pool);
				cards::PgCardRepository repository(session);
				feedback::PgCardFeedbackRepository rows(session);
				cards::PgCardRevisionRepository revisions(session);
				feedback::CardFeedbackService feedback(session, repository, rows, revisions);
				domain::RecordCardFeedbackInput poor;
				poor.rating = "poor";
				for (int i = 0; i < ROUNDS; ++i) {
					const auto& id = ids[static_cast<std::size_t>(i)];
					(void)feedback.record(id, poor);
					(void)feedback.record(id, poor);
					start.arrive_and_wait();
					(void)feedback.record(id, poor);
				}
			} catch (...) {
				feedback_error = std::current_exception();
				start.arrive_and_drop();
			}
		});
	}
	if (replace_error) std::rethrow_exception(replace_error);
	if (feedback_error) std::rethrow_exception(feedback_error);
	for (const auto& id : ids) {
		//どちらが先でも、置き換えと評価のアーカイブの両方が残る
		const auto stored = f.cards.require_by_id(id);
		GN_CHECK(stored.superseded_by.has_value());
		GN_CHECK(stored.retired_at.has_value());
	}
}

GN_TEST_MAIN()
