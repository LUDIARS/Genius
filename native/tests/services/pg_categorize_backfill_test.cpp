// Domain: cards-store
//test/services/categorize-backfill.test.ts の移植 (PostgreSQL 版、W4b-4)。ケース名は TS の it('…') と同じ
#include <deque>
#include <string>
#include <vector>

#include "categories/pg_category_repository.hpp"
#include "check.hpp"
#include "classify/text_llm_classifier.hpp"
#include "services/card_service_fixture.hpp"
#include "services/categorize_backfill.hpp"

using namespace gn;

namespace {

class QueueLlm final : public distill::DistillLlm {
public:
	explicit QueueLlm(std::deque<std::string> responses) : responses_(std::move(responses)) {}
	std::vector<distill::DistillCompletionRequest> requests;

	void assert_ready() override {}
	std::string complete(const distill::DistillCompletionRequest& request) override {
		requests.push_back(request);
		if (responses_.empty()) throw std::runtime_error("Fake LLM response queue exhausted");
		std::string response = std::move(responses_.front());
		responses_.pop_front();
		return response;
	}

private:
	std::deque<std::string> responses_;
};

//id を決めて足す (処理の順は id の順。ULID は同じミリ秒の中の順を保証しない)
domain::CloneCard insert_card(pg::Session& session, const std::string& id, const std::string& source_ref,
	std::optional<std::string> category = std::nullopt, const std::string& visibility = "sensitive") {
	cards::PgCardRepository repository(session, { .id_factory = [id] { return id; }, .clock = [] { return std::int64_t{ 1'000 }; } });
	domain::CreateCardInput in;
	in.domain = "work";
	in.visibility = visibility;
	in.category = std::move(category);
	in.situation = source_ref + " situation";
	in.judgment = source_ref + " judgment";
	in.rationale = source_ref + " rationale";
	in.confidence = 0.5;
	in.source_ref = source_ref;
	in.source_tier = 1;
	return repository.create(in);
}

struct Fixture : test::PgMigratedSession {
	std::string output;
	cards::PgCardRepository cards{ session };

	services::CategorizeBackfillResult run(distill::DistillLlm& llm) {
		classify::TextLlmClassifier classifier(llm);
		services::CategorizeBackfillService service({ .categories = categories::PgCategoryRepository(session).list(), .classifier = classifier, .pool = *pool,
			.write_stdout = [this](const std::string& text) { output += text; } });
		return service.run();
	}
	bool printed(const std::string& text) const { return output.find(text) != std::string::npos; }
};

services::CategorizeBackfillResult counts(std::int64_t scanned, std::int64_t categorized, std::int64_t failed) {
	return { .scanned = scanned, .categorized = categorized, .failed = failed };
}

}

GN_TEST("classifies only NULL-category cards and reports progress on stdout") {
	Fixture f;
	const auto first = insert_card(f.session, "card-1", "fixture:first");
	const auto second = insert_card(f.session, "card-2", "fixture:second");
	const auto already = insert_card(f.session, "card-3", "fixture:already", "general");
	QueueLlm llm({ R"({"label":"impl-design"})", R"({"label":"workflow"})" });

	GN_CHECK(f.run(llm) == counts(2, 2, 0));

	GN_CHECK(f.cards.require_by_id(first.id).category == std::string("impl-design"));
	GN_CHECK(f.cards.require_by_id(second.id).category == std::string("workflow"));
	GN_CHECK(f.cards.require_by_id(already.id).category == std::string("general"));
	//ベクトルの表にも updated_at にも触らない
	GN_CHECK_EQ(f.cards.require_by_id(first.id).updated_at, first.updated_at);
	GN_CHECK(f.printed("2 card(s) without a category"));
	GN_CHECK(f.printed("1/2 " + first.id + " -> impl-design"));
	GN_CHECK(f.printed("2/2 " + second.id + " -> workflow"));
	GN_CHECK(f.printed("done: 2/2"));
	for (const auto& request : llm.requests) GN_CHECK(request.purpose == distill::DistillPurpose::categorize);
	GN_CHECK(llm.requests.at(0).system_prompt.find("- impl-design: ") != std::string::npos);
	const auto prompt = std::get<std::string>(llm.requests.at(0).prompt);
	GN_CHECK(prompt.find("fixture:first situation") != std::string::npos);
	GN_CHECK(prompt.find("rationale") == std::string::npos);
}

GN_TEST("skips a card whose classification keeps failing and continues (Memoria #736)") {
	Fixture f;
	const auto failing = insert_card(f.session, "card-1-reject", "fixture:reject");
	const auto surviving = insert_card(f.session, "card-2-survive", "fixture:survive");
	const std::string off_vocabulary = R"({"label":"not-a-category"})";
	//1 枚目は 3 回とも語彙の外なので、そのカードだけの失敗として飛ばす
	QueueLlm llm({ off_vocabulary, off_vocabulary, off_vocabulary, R"({"label":"workflow"})" });

	GN_CHECK(f.run(llm) == counts(2, 1, 1));

	//失敗したカードは NULL のまま残り、次の categorize --missing が拾い直す
	GN_CHECK(!f.cards.require_by_id(failing.id).category);
	GN_CHECK(f.cards.require_by_id(surviving.id).category == std::string("workflow"));
	GN_CHECK(f.printed("1/2 " + failing.id + " failed"));
	GN_CHECK(f.printed("1 failed (left NULL for the next run)"));
}

GN_TEST("counts a persistence failure as a skipped card and keeps going (Memoria #736)") {
	Fixture f;
	const auto rejected = insert_card(f.session, "card-1-rejected", "fixture:persist-fails");
	const auto surviving = insert_card(f.session, "card-2-survive", "fixture:persist-ok");
	//UPDATE の失敗 (制約違反・トリガなど) も 1 枚ごとに隔離する
	f.session.execute("CREATE FUNCTION reject_categorize() RETURNS trigger LANGUAGE plpgsql AS $$ BEGIN RAISE EXCEPTION 'categorize rejected'; END $$");
	f.session.execute("CREATE TRIGGER reject_categorize BEFORE UPDATE OF category ON clone_cards FOR EACH ROW WHEN (NEW.id = 'card-1-rejected')\n"
		"EXECUTE FUNCTION reject_categorize()");
	QueueLlm llm({ R"({"label":"workflow"})", R"({"label":"workflow"})" });

	GN_CHECK(f.run(llm) == counts(2, 1, 1));

	GN_CHECK(!f.cards.require_by_id(rejected.id).category);
	GN_CHECK(f.cards.require_by_id(surviving.id).category == std::string("workflow"));
	GN_CHECK(f.printed("1/2 " + rejected.id + " failed"));
}

//--- C++ 版で足したケース ------------------------------------------------------------------------------

GN_TEST("scans more cards than one page in id order") {
	Fixture f;
	std::deque<std::string> responses;
	for (int i = 0; i < 205; ++i) {
		insert_card(f.session, "card-" + std::to_string(1000 + i), "fixture:page-" + std::to_string(i));
		responses.emplace_back(R"({"label":"general"})");
	}
	QueueLlm llm(std::move(responses));
	GN_CHECK(f.run(llm) == counts(205, 205, 0));
	GN_CHECK(f.printed("1/205 card-1000 -> general"));
	GN_CHECK(f.printed("205/205 card-1204 -> general"));
}

GN_TEST("does not overwrite a category set while the card was being classified and declares only public cards as public") {
	Fixture f;
	insert_card(f.session, "card-1", "fixture:race", std::nullopt, "public");
	insert_card(f.session, "card-2", "fixture:sensitive");
	class RacingClassifier final : public classify::Classifier {
	public:
		explicit RacingClassifier(pg::Session& session) : session_(session) {}
		std::vector<classify::Disclosure> disclosures;
		classify::NoulJudgment noul(const classify::NoulRequest&) override { throw std::logic_error("not used"); }
		classify::ChoiceJudgment choice(const classify::ChoiceRequest& request) override {
			disclosures.push_back(request.disclosure);
			session_.execute("UPDATE clone_cards SET category = 'review' WHERE id = 'card-1' AND category IS NULL");
			return { "workflow", 1 };
		}

	private:
		pg::Session& session_;
	} classifier(f.session);
	services::CategorizeBackfillService service({ .categories = { { "workflow", "w", 1 } }, .classifier = classifier, .pool = *f.pool,
		.write_stdout = [&](const std::string& text) { f.output += text; } });
	GN_CHECK(service.run() == counts(2, 1, 0));
	GN_CHECK(f.cards.require_by_id("card-1").category == std::string("review"));
	GN_CHECK(f.printed("1/2 card-1 -> workflow (skipped: categorized concurrently)"));
	const std::vector<classify::Disclosure> expected{ classify::Disclosure::public_, classify::Disclosure::local_only };
	GN_CHECK(classifier.disclosures == expected);
	GN_CHECK_THROWS_WITH(services::CategorizeBackfillService({ .categories = {}, .classifier = classifier, .pool = *f.pool, .write_stdout = [](const std::string&) {} }),
		std::invalid_argument, "non-empty category vocabulary");
}

GN_TEST_MAIN()
