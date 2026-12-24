// Domain: session-discard
//test/ingest/ended-session-discard.test.ts の取り込みの移植 (PostgreSQL 版、W4b-4)。ケース名は TS の it('…') と同じ
//  transcript → ClaudeJsonlReader → EndedSessionDistiller → DistillationService → CardService → PostgreSQL を通しで動かし、
//  終わったセッションの末尾の未回答の判断が discarded のカードになるところまでを見る。偽物は LLM・埋め込み・Concordia の答えだけ
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "distill/distillation_service.hpp"
#include "ingest/distillation_service_distiller.hpp"
#include "ingest/ended_session_distiller.hpp"
#include "ingest/pg_ingest_harness.hpp"
#include "ingest/transcript_fixture.hpp"
#include "readers/claude_jsonl_reader.hpp"
#include "services/card_service_fixture.hpp"

using namespace gn;
using namespace gn::test;

namespace {

//末尾の ask を含む部分からは「末尾」のカード、それ以外からは「答えた」カードを返す
class ContentAwareLlm final : public distill::DistillLlm {
public:
	void assert_ready() override {}
	std::string complete(const distill::DistillCompletionRequest& request) override {
		if (request.purpose != distill::DistillPurpose::cards) throw std::runtime_error("unexpected purpose");
		std::string text;
		if (const auto* whole = std::get_if<std::string>(&request.prompt)) {
			text = *whole;
		} else {
			auto stream = std::get<readers::ContentStreamFactory>(request.prompt)();
			while (auto chunk = stream->next()) text += *chunk;
		}
		const bool is_tail = text.find("```ask") != std::string::npos;
		json::Value card = json::Value::object();
		card.set("domain", "work");
		card.set("visibility", "public");
		card.set("category", "review");
		card.set("situation", is_tail ? "Choosing between A and B" : "Missing input handling");
		card.set("judgment", is_tail ? "Take A (assistant proposal, unanswered)" : "Fail explicitly");
		card.set("rationale", is_tail ? "Never confirmed" : "Silent fallback hides bugs");
		card.set("tags", json::Value(json::Value::Array{}));
		card.set("confidence", 0.7);
		json::Value::Array cards;
		cards.push_back(std::move(card));
		json::Value output = json::Value::object();
		output.set("cards", json::Value(std::move(cards)));
		return json::stringify(output);
	}
};

//別々の点に置き、重複の判定で統合が起きないようにする
class SpreadingEmbedder final : public FixedEmbedder {
public:
	std::vector<embedding::Vector> embed(std::span<const std::string> texts) override {
		std::vector<embedding::Vector> vectors;
		for (std::size_t i = 0; i < texts.size(); ++i) vectors.push_back(unit_vector(next_++ % DIMENSION));
		return vectors;
	}

private:
	std::size_t next_ = 0;
};

struct Pipeline : PgMigratedSession {
	SpreadingEmbedder embedder;
	PassThroughGate gate;
	ContentAwareLlm llm;
	Warnings warnings;
	cards::PgCardRepository cards{ session };
	services::CardService service{ { .pool = *pool, .embedder = embedder, .public_card_gate = gate } };
	services::PgDistillationCardGateway gateway{ *pool, embedder, service };
	distill::DistillationService distillation{ { .card_gateway = &gateway, .category_names = { "review" }, .llm = &llm, .prompt = "distill",
		.public_card_gate = &gate, .saved_card_sink = nullptr } };
	ingest::DistillationServiceDistiller inner{ distillation };

	distill::DistillationResult ingest_once(const TempDir& root, FixtureSessions& sessions) {
		ingest::EndedSessionDistiller distiller({ .inner = inner, .sessions = sessions, .warning_sink = warnings.sink() });
		readers::ClaudeJsonlReader reader(root.path().string());
		const auto batch = reader.list_documents(std::nullopt);
		GN_CHECK_EQ(batch.documents.size(), std::size_t{ 1 });
		return distiller.distill(reader.read_document(batch.documents[0]));
	}
	std::int64_t count_all() {
		cards::CardCountOptions options;
		options.include_discarded = true;
		return cards.count(options);
	}
};

}

GN_TEST("stores the unanswered tail of an ended session as discarded and keeps the answered part active") {
	Pipeline p;
	const TempDir root;
	write_transcript(root, {
		environment_record({ lictor_directory(SESSION_ID) }),
		turn("user", "入力が欠けたらどうする?"),
		turn("assistant", "明示的に失敗させます。"),
		turn("user", "親セッション " + OTHER_ID + " から: 次の選択をして"),
		turn("assistant", ASK_TEXT),
	});
	FixtureSessions sessions(sessions::SessionEndState::ended("ended"));

	const auto result = p.ingest_once(root, sessions);

	const std::vector<std::string> expected_lookups{ SESSION_ID };
	GN_CHECK(sessions.lookups == expected_lookups);
	GN_CHECK_EQ(result.cards_created, 1);
	const auto active = p.cards.list();
	GN_CHECK(active.size() == 1 && active[0].judgment == "Fail explicitly");
	cards::CardListFilters filters;
	filters.include_discarded = true;
	std::vector<domain::CloneCard> discarded;
	for (const auto& card : p.cards.list(filters)) {
		if (card.discarded_at) discarded.push_back(card);
	}
	GN_CHECK_EQ(discarded.size(), std::size_t{ 1 });
	GN_CHECK_EQ(discarded[0].judgment, std::string("Take A (assistant proposal, unanswered)"));
	GN_CHECK(discarded[0].discard_reason == std::string("ended-session"));
}

GN_TEST("does not discard anything when Concordia cannot confirm the session ended") {
	Pipeline p;
	const TempDir root;
	write_transcript(root, { environment_record({ lictor_directory(SESSION_ID) }), turn("user", "次の選択をして"), turn("assistant", ASK_TEXT) });
	FixtureSessions sessions(sessions::SessionEndState::unknown("Concordia unreachable: ECONNREFUSED"));

	(void)p.ingest_once(root, sessions);

	GN_CHECK_EQ(p.count_all(), std::int64_t{ 1 });
	GN_CHECK_EQ(p.cards.count(), std::int64_t{ 1 });
	GN_CHECK(p.warnings.any_contains("could not be confirmed as ended"));
}

GN_TEST("does not discard while the session is still live") {
	Pipeline p;
	const TempDir root;
	write_transcript(root, { environment_record({ lictor_directory(SESSION_ID) }), turn("user", "次の選択をして"), turn("assistant", ASK_TEXT) });
	FixtureSessions sessions(sessions::SessionEndState::live("active"));
	(void)p.ingest_once(root, sessions);
	GN_CHECK_EQ(p.cards.count(), std::int64_t{ 1 });
	GN_CHECK_EQ(p.count_all(), std::int64_t{ 1 });
}

GN_TEST("does not ask Concordia when the ask was answered") {
	Pipeline p;
	const TempDir root;
	write_transcript(root, { environment_record({ lictor_directory(SESSION_ID) }), turn("assistant", ASK_TEXT), turn("user", "A"),
		turn("assistant", "A で進めます。") });
	FixtureSessions sessions(sessions::SessionEndState::ended("ended"));
	(void)p.ingest_once(root, sessions);
	GN_CHECK(sessions.lookups.empty());
	GN_CHECK_EQ(p.count_all(), p.cards.count());
}

//--- C++ 版で足したケース ------------------------------------------------------------------------------

GN_TEST("ingests the same ended transcript twice without adding cards") {
	Pipeline p;
	const TempDir root;
	write_transcript(root, { environment_record({ lictor_directory(SESSION_ID) }), turn("user", "入力が欠けたらどうする?"),
		turn("assistant", "明示的に失敗させます。"), turn("user", "次の選択をして"), turn("assistant", ASK_TEXT) });
	FixtureSessions sessions(sessions::SessionEndState::ended("ended"));
	(void)p.ingest_once(root, sessions);
	const auto again = p.ingest_once(root, sessions);
	GN_CHECK_EQ(again.cards_created, 0);
	GN_CHECK_EQ(p.count_all(), std::int64_t{ 2 });
	GN_CHECK_EQ(p.cards.count(), std::int64_t{ 1 });
}

GN_TEST_MAIN()
