// Domain: active-questioning
//test/questions/active-questioning.test.ts の移植 (PostgreSQL 版、W4b-2)。ケース名は TS の it('…') と同じ
#include <span>
#include <string>
#include <vector>

#include "check.hpp"
#include "classify/text_llm_classifier.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "pg/values.hpp"
#include "pg_migrated_session.hpp"
#include "questions/contradiction_detector.hpp"
#include "questions/pg_gap_repository.hpp"
#include "questions/pg_question_repository.hpp"
#include "questions/question_generation_service.hpp"

using namespace gn::questions;
using gn::distill::DistillCompletionRequest;
using gn::distill::DistillPurpose;

namespace {

class EchoQuestionLlm : public gn::distill::DistillLlm {
public:
	std::vector<DistillCompletionRequest> requests;

	void assert_ready() override {}
	std::string complete(const DistillCompletionRequest& request) override {
		requests.push_back(request);
		if (request.purpose == DistillPurpose::contradiction_check) return R"({"yes":true,"reason":"opposite instructions"})";
		const auto* prompt = std::get_if<std::string>(&request.prompt);
		if (request.purpose != DistillPurpose::question_generation || prompt == nullptr) throw std::runtime_error("Unexpected purpose");
		const gn::json::Value decoded = gn::json::parse(*prompt);
		gn::json::Value output = gn::json::Value::object();
		output.set("question", "この場面では、どの判断を採用しますか？");
		output.set("context", "既存カードでは判断を確定できません。");
		for (const auto& member : decoded.find("control")->members()) output.set(member.key, member.value);
		return gn::json::stringify(output);
	}
};

class DowngradingGate : public gn::distill::PublicCardGate {
public:
	gn::domain::DistilledCard check(const gn::domain::DistilledCard& card) override {
		auto out = card;
		out.visibility = "sensitive";
		return out;
	}
};

gn::embedding::Vector vector_for(const std::string& text) {
	gn::embedding::Vector vector(1024, 0.0);
	if (text == "same situation one") {
		vector[0] = 1;
	} else if (text == "same situation two") {
		vector[0] = 0.99;
		vector[1] = 0.01;
	} else if (text == "always choose A") {
		vector[0] = 1;
	} else if (text == "never choose A") {
		vector[0] = -1;
	} else {
		vector[1] = 1;
	}
	return vector;
}

class TextEmbeddingClient : public gn::embedding::EmbeddingClient {
public:
	int calls = 0;
	const std::string& model() const override { return model_; }
	int dimension() const override { return 1024; }
	void assert_ready() override {}
	std::vector<gn::embedding::Vector> embed(std::span<const std::string> texts) override {
		++calls;
		std::vector<gn::embedding::Vector> out;
		for (const auto& text : texts) out.push_back(vector_for(text));
		return out;
	}

private:
	std::string model_ = "fake";
};

struct CardRow {
	std::string id;
	std::optional<std::string> category;
	double confidence = 0.9;
	std::string situation;
	std::string judgment;
	std::string visibility = "public";
};

void insert_card(gn::pg::Session& session, const CardRow& card) {
	gn::pg::Params params;
	params.text(card.id).text(card.visibility).text(card.category).text(card.situation).text(card.judgment).text("fixture:" + card.id).real(card.confidence);
	session.execute(
		"INSERT INTO clone_cards(id, domain, visibility, category, situation, judgment, rationale, tags, source_ref, source_tier, confidence,\n"
		"  superseded_by, retired_at, created_at, updated_at)\n"
		"VALUES ($1, 'work', $2, $3, $4, $5, 'because', '[]', $6, 1, $7, NULL, NULL, 1, 1)",
		params.views());
}

gn::config::QuestionsConfig questions_config(std::int64_t max_per_run, std::int64_t max_open) {
	gn::config::QuestionsConfig config;
	config.enabled = true;
	config.max_per_run = max_per_run;
	config.max_open = max_open;
	config.low_confidence_below = 0.5;
	config.retrieval_miss_below = 0.5;
	config.discord_enabled = true;
	return config;
}

}

GN_TEST("prioritizes retrieval misses, applies the public gate, and obeys both caps") {
	gn::test::PgMigratedSession db;
	db.session.execute(
		"INSERT INTO query_log(id, text, domain, visibility, categories, top_similarity, result_count, created_at)\n"
		"VALUES ('LOG1', 'How should this be decided?', 'work', 'public', '[\"review\"]', 0.2, 1, 10)");
	insert_card(db.session, { .id = "CARD1", .category = "impl-design", .confidence = 0.1, .situation = "Low-confidence situation", .judgment = "Tentative choice" });
	int next = 0;
	PgQuestionRepository questions{ db.session, { [] { return std::int64_t{ 100 }; }, [&] { return "ID" + std::to_string(++next); } } };
	PgGapRepository gaps{ db.session };
	EchoQuestionLlm llm;
	DowngradingGate gate;
	QuestionGenerationService service({ .config = questions_config(1, 1), .contradictions = [](std::int64_t) { return std::vector<GapEvidence>{}; },
		.gaps = gaps, .llm = llm, .public_card_gate = gate, .questions = questions, .warning_sink = {} });

	const auto first = service.generate();
	const auto second = service.generate();

	GN_CHECK_EQ(first.created.size(), std::size_t{ 1 });
	GN_CHECK_EQ(first.created[0].gap_kind, std::string("retrieval-miss"));
	GN_CHECK_EQ(first.created[0].category, std::string("review"));
	GN_CHECK_EQ(first.created[0].visibility, std::string("sensitive"));
	const std::vector<QuestionTarget> expected_targets{ { "query_log", "LOG1" } };
	GN_CHECK(first.created[0].targets == expected_targets);
	GN_CHECK(second.created.empty());
	GN_CHECK_EQ(second.open_count, std::int64_t{ 1 });
	GN_CHECK_EQ(llm.requests.size(), std::size_t{ 1 });
	GN_CHECK(llm.requests[0].purpose == DistillPurpose::question_generation);
	//根拠は control と evidence に分けて渡す (JSON.stringify と同じ綴り)
	GN_CHECK_EQ(std::get<std::string>(llm.requests[0].prompt),
		std::string(R"({"control":{"category":"review","domain":"work","visibility":"public","gapKind":"retrieval-miss","targets":[{"kind":"query_log","id":"LOG1"}]},)"
					R"("evidence":{"query":"How should this be decided?","domain":"work","visibility":"public","categories":["review"],"topSimilarity":0.2,"resultCount":1}})"));
}

GN_TEST("uses situation-only neighbors and judgment-only similarity before LLM confirmation") {
	gn::test::PgMigratedSession db;
	insert_card(db.session, { .id = "CARD1", .category = "review", .situation = "same situation one", .judgment = "always choose A" });
	insert_card(db.session, { .id = "CARD2", .category = "review", .situation = "same situation two", .judgment = "never choose A" });
	insert_card(db.session, { .id = "CARD3", .category = "review", .situation = "unrelated situation", .judgment = "choose C" });
	EchoQuestionLlm llm;
	TextEmbeddingClient embedder;
	PgGapRepository gaps{ db.session };
	gn::classify::TextLlmClassifier classifier(llm);
	PgQuestionRepository questions{ db.session };
	ContradictionDetector detector({ .embedder = embedder, .gaps = gaps, .classifier = classifier, .questions = questions,
		.situation_similarity_min = 0.85, .judgment_similarity_max = 0.5, .contradiction_threshold = 0.6, .warning_sink = {} });

	const auto found = detector.detect(5);

	GN_CHECK_EQ(found.size(), std::size_t{ 1 });
	GN_CHECK(found[0].primary_target == (QuestionTarget{ "card-pair", "CARD1:CARD2" }));
	GN_CHECK(found[0].targets == (std::vector<QuestionTarget>{ { "card-pair", "CARD1:CARD2" }, { "card-context", "CARD1" }, { "card-context", "CARD2" } }));
	GN_CHECK_EQ(found[0].category, std::string("review"));
	GN_CHECK_EQ(found[0].visibility, std::string("public"));
	GN_CHECK_EQ(llm.requests.size(), std::size_t{ 1 });
	GN_CHECK(llm.requests[0].purpose == DistillPurpose::contradiction_check);
}

//--- C++ 版で足したケース ---

GN_TEST("skips a pair that was already asked and keeps sensitive pairs local") {
	gn::test::PgMigratedSession db;
	insert_card(db.session, { .id = "CARD1", .category = "review", .situation = "same situation one", .judgment = "always choose A", .visibility = "sensitive" });
	insert_card(db.session, { .id = "CARD2", .category = "writing", .situation = "same situation two", .judgment = "never choose A", .visibility = "sensitive" });
	EchoQuestionLlm llm;
	TextEmbeddingClient embedder;
	PgGapRepository gaps{ db.session };
	PgQuestionRepository questions{ db.session };
	//判定に渡った disclosure を見るため、TextLlmClassifier を包む
	class Recording : public gn::classify::Classifier {
	public:
		explicit Recording(gn::distill::DistillLlm& llm) : inner_(llm) {}
		std::vector<gn::classify::Disclosure> disclosures;
		gn::classify::NoulJudgment noul(const gn::classify::NoulRequest& request) override {
			disclosures.push_back(request.disclosure);
			return inner_.noul(request);
		}
		gn::classify::ChoiceJudgment choice(const gn::classify::ChoiceRequest& request) override { return inner_.choice(request); }

	private:
		gn::classify::TextLlmClassifier inner_;
	} classifier(llm);
	ContradictionDetector detector({ .embedder = embedder, .gaps = gaps, .classifier = classifier, .questions = questions,
		.situation_similarity_min = 0.85, .judgment_similarity_max = 0.5, .contradiction_threshold = 0.6, .warning_sink = {} });

	const auto found = detector.detect(5);
	GN_CHECK_EQ(found.size(), std::size_t{ 1 });
	GN_CHECK_EQ(found[0].visibility, std::string("sensitive"));
	//カテゴリが違えば general
	GN_CHECK_EQ(found[0].category, std::string("general"));
	GN_CHECK(classifier.disclosures == (std::vector<gn::classify::Disclosure>{ gn::classify::Disclosure::local_only }));

	GeneratedQuestion asked{ .question = "Q", .context = "C", .category = "general", .domain = "work", .visibility = "sensitive",
		.gap_kind = "contradiction", .targets = found[0].targets };
	questions.create_open(asked, 10);
	GN_CHECK(detector.detect(5).empty());
	GN_CHECK(detector.detect(0).empty());
}

GN_TEST("skips a candidate whose contradiction check fails and warns without its content") {
	gn::test::PgMigratedSession db;
	insert_card(db.session, { .id = "CARD1", .category = "review", .situation = "same situation one", .judgment = "always choose A" });
	insert_card(db.session, { .id = "CARD2", .category = "review", .situation = "same situation two", .judgment = "never choose A" });
	class Failing : public gn::classify::Classifier {
	public:
		gn::classify::NoulJudgment noul(const gn::classify::NoulRequest&) override { throw std::runtime_error("backend down: always choose A"); }
		gn::classify::ChoiceJudgment choice(const gn::classify::ChoiceRequest&) override { throw std::runtime_error("unused"); }
	} classifier;
	TextEmbeddingClient embedder;
	PgGapRepository gaps{ db.session };
	PgQuestionRepository questions{ db.session };
	std::vector<std::string> warnings;
	ContradictionDetector detector({ .embedder = embedder, .gaps = gaps, .classifier = classifier, .questions = questions,
		.situation_similarity_min = 0.85, .judgment_similarity_max = 0.5, .contradiction_threshold = 0.6,
		.warning_sink = [&](const std::string& m) { warnings.push_back(m); } });
	GN_CHECK(detector.detect(5).empty());
	GN_CHECK(warnings == (std::vector<std::string>{ "[questions] contradiction LLM check failed; candidate skipped" }));
	GN_CHECK_THROWS_WITH(ContradictionDetector({ .embedder = embedder, .gaps = gaps, .classifier = classifier, .questions = questions,
							 .situation_similarity_min = 1, .judgment_similarity_max = 0.5, .contradiction_threshold = 0.6, .warning_sink = {} }),
		std::invalid_argument, "situationSimilarityMin");
}

GN_TEST("orders retrieval misses with zero results first and unmeasured similarity before low similarity") {
	gn::test::PgMigratedSession db;
	db.session.execute(
		"INSERT INTO query_log(id, text, domain, visibility, categories, top_similarity, result_count, created_at) VALUES\n"
		"  ('LOW', 'low', 'hobby', NULL, 'not json', 0.1, 2, 10),\n"
		"  ('NULLSIM', 'null', NULL, 'public', '[\"a\",\"b\"]', NULL, 1, 10),\n"
		"  ('ZERO', 'zero', 'work', 'public', NULL, 0.4, 0, 10),\n"
		"  ('GOOD', 'good', 'work', 'public', NULL, 0.9, 3, 10)");
	PgGapRepository gaps{ db.session };
	const auto misses = gaps.list_retrieval_misses(0.5, 10);
	std::vector<std::string> ids;
	for (const auto& gap : misses) ids.push_back(gap.primary_target.id);
	GN_CHECK(ids == (std::vector<std::string>{ "ZERO", "NULLSIM", "LOW" }));
	//domain が無ければ work、visibility が無ければ sensitive、カテゴリが 1 つに決まらなければ general
	GN_CHECK_EQ(misses[1].domain, std::string("work"));
	GN_CHECK_EQ(misses[2].visibility, std::string("sensitive"));
	GN_CHECK_EQ(misses[1].category, std::string("general"));
	GN_CHECK_EQ(gn::json::stringify(misses[2].prompt_evidence),
		std::string(R"({"query":"low","domain":"hobby","visibility":null,"categories":[],"topSimilarity":0.1,"resultCount":2})"));
	GN_CHECK_THROWS_WITH(gaps.list_retrieval_misses(1, 10), std::invalid_argument, "retrieval-miss threshold must be between 0 and 1");
	GN_CHECK_THROWS_WITH(gaps.list_retrieval_misses(0.5, 0), std::invalid_argument, "gap limit must be positive");
}

GN_TEST("lists low-confidence, curation and category gaps that were not asked yet") {
	gn::test::PgMigratedSession db;
	insert_card(db.session, { .id = "LOW1", .category = "review", .confidence = 0.2, .situation = "s", .judgment = "j" });
	insert_card(db.session, { .id = "LOW2", .category = std::nullopt, .confidence = 0.1, .situation = "s", .judgment = "j" });
	insert_card(db.session, { .id = "RETIRED", .category = "review", .confidence = 0.9, .situation = "s", .judgment = "j" });
	db.session.execute("UPDATE clone_cards SET retired_at = 5 WHERE id = 'RETIRED'");
	db.session.execute(
		"INSERT INTO clone_card_revisions(id, card_id, changed_fields, changed_by, changed_at) VALUES\n"
		"  ('r1', 'RETIRED', '[\"retired_at\",\"retired_reason\"]', 'ui', 7),\n"
		"  ('r2', 'LOW1', '[\"judgment\"]', 'ui', 8)");
	PgGapRepository gaps{ db.session };

	const auto low = gaps.list_low_confidence(0.5, 10);
	GN_CHECK_EQ(low.size(), std::size_t{ 2 });
	GN_CHECK_EQ(low[0].primary_target.id, std::string("LOW2"));
	//カテゴリの無いカードは general
	GN_CHECK_EQ(low[0].category, std::string("general"));
	GN_CHECK_EQ(gn::json::stringify(*low[1].prompt_evidence.find("signal")), std::string(R"({"confidence":0.2})"));

	const auto curation = gaps.list_curation(10);
	GN_CHECK_EQ(curation.size(), std::size_t{ 1 });
	GN_CHECK_EQ(curation[0].primary_target.id, std::string("RETIRED"));
	GN_CHECK_EQ(gn::json::stringify(*curation[0].prompt_evidence.find("signal")), std::string(R"({"changedAt":7,"retired":true,"visibility":"public"})"));

	//中央値より少ない (または 0 件の) カテゴリだけ。review は active が 1 枚
	const auto categories = gaps.list_category_gaps(100);
	GN_CHECK(!categories.empty());
	for (const auto& gap : categories) GN_CHECK(gap.category != "review");
	GN_CHECK_EQ(categories[0].visibility, std::string("sensitive"));

	PgQuestionRepository questions{ db.session };
	questions.create_open({ .question = "Q", .context = "C", .category = "review", .domain = "work", .visibility = "public", .gap_kind = "low-confidence",
						 .targets = { { "card", "LOW2" } } },
		10);
	GN_CHECK_EQ(gaps.list_low_confidence(0.5, 10).size(), std::size_t{ 1 });
	GN_CHECK_EQ(gaps.list_active_cards().size(), std::size_t{ 2 });
}

GN_TEST("keeps generating after one detector fails and stops at maxOpen") {
	gn::test::PgMigratedSession db;
	insert_card(db.session, { .id = "LOW1", .category = "review", .confidence = 0.2, .situation = "s", .judgment = "j" });
	insert_card(db.session, { .id = "LOW2", .category = "review", .confidence = 0.3, .situation = "s", .judgment = "j" });
	int next = 0;
	PgQuestionRepository questions{ db.session, { [] { return std::int64_t{ 100 }; }, [&] { return "ID" + std::to_string(++next); } } };
	PgGapRepository gaps{ db.session };
	EchoQuestionLlm llm;
	DowngradingGate gate;
	std::vector<std::string> warnings;
	QuestionGenerationService service({ .config = questions_config(5, 2),
		.contradictions = [](std::int64_t) -> std::vector<GapEvidence> { throw std::runtime_error("embedder down"); }, .gaps = gaps, .llm = llm,
		.public_card_gate = gate, .questions = questions, .warning_sink = [&](const std::string& m) { warnings.push_back(m); } });
	const auto result = service.generate();
	GN_CHECK_EQ(result.created.size(), std::size_t{ 2 });
	GN_CHECK_EQ(result.open_count, std::int64_t{ 2 });
	GN_CHECK(warnings == (std::vector<std::string>{ "[questions] one gap detector failed; remaining detectors continue" }));

	auto disabled_config = questions_config(5, 2);
	disabled_config.enabled = false;
	QuestionGenerationService disabled({ .config = disabled_config, .contradictions = [](std::int64_t) { return std::vector<GapEvidence>{}; },
		.gaps = gaps, .llm = llm, .public_card_gate = gate, .questions = questions, .warning_sink = [&](const std::string& m) { warnings.push_back(m); } });
	GN_CHECK(disabled.generate().created.empty());
	GN_CHECK_EQ(warnings.back(), std::string("[questions] question generation is disabled (questions.enabled is false)"));
}

GN_TEST_MAIN()
