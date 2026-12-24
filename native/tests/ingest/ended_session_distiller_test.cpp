// Domain: session-discard
//終わったセッションの transcript の蒸留 (test/ingest/ended-session-discard.test.ts の取り込みと probe の部分)
//  内側の蒸留器を記録する偽物にして、どの turn が普通の蒸留と discarded の蒸留へ渡るかを見る。
//  本物の CardService で「末尾のカードが discarded になる」までを通すのは pg_ended_session_discard_test.cpp (W4b-4)
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "ingest/ended_session_distiller.hpp"
#include "ingest/ingest_fakes.hpp"
#include "ingest/transcript_fixture.hpp"
#include "readers/claude_jsonl_reader.hpp"
#include "readers/claude_session_origin.hpp"
#include "temp_dir.hpp"

using namespace gn;
using namespace gn::test;

namespace {

std::string text_of(const readers::SourceDocumentContent& content) {
	if (const auto* text = std::get_if<std::string>(&content)) return *text;
	std::string all;
	auto stream = std::get<readers::ContentStreamFactory>(content)();
	while (auto chunk = stream->next()) all += *chunk;
	return all;
}

class RecordingDistiller final : public ingest::DiscardCapableDistiller {
public:
	std::vector<std::string> distilled;
	std::vector<std::pair<std::string, std::string>> discarded;	//本文と理由

	distill::DistillationResult distill(const readers::SourceDocument& document) override {
		distilled.push_back(text_of(document.content));
		return { .cards_created = 1, .cards_merged = 0 };
	}
	distill::DiscardedDistillationResult distill_discarded(const readers::SourceDocument& document, const std::string& reason) override {
		discarded.emplace_back(text_of(document.content), reason);
		return { .cards_discarded = 1 };
	}
};

void ingest_once(const test::TempDir& root, FixtureSessions& sessions, RecordingDistiller& inner, test::Warnings& warnings,
	distill::DistillationResult& result) {
	ingest::EndedSessionDistiller distiller({ .inner = inner, .sessions = sessions, .warning_sink = warnings.sink() });
	readers::ClaudeJsonlReader reader(root.path().string());
	const auto batch = reader.list_documents(std::nullopt);
	GN_CHECK_EQ(batch.documents.size(), std::size_t{ 1 });
	result = distiller.distill(reader.read_document(batch.documents[0]));
}

}

GN_TEST("stores the unanswered tail of an ended session as discarded and keeps the answered part active") {
	test::TempDir root;
	write_transcript(root, {
		environment_record({ lictor_directory(SESSION_ID) }),
		turn("user", "入力が欠けたらどうする?"),
		turn("assistant", "明示的に失敗させます。"),
		turn("user", "親セッション " + OTHER_ID + " から: 次の選択をして"),
		turn("assistant", ASK_TEXT),
	});
	FixtureSessions sessions(sessions::SessionEndState::ended("ended"));
	RecordingDistiller inner;
	test::Warnings warnings;
	distill::DistillationResult result;
	ingest_once(root, sessions, inner, warnings, result);

	GN_CHECK(sessions.lookups == std::vector<std::string>{ SESSION_ID });
	GN_CHECK_EQ(result.cards_created, 1);
	GN_CHECK_EQ(inner.distilled.size(), std::size_t{ 1 });
	GN_CHECK(inner.distilled[0].find("入力が欠けたらどうする?") != std::string::npos);
	GN_CHECK(inner.distilled[0].find("```ask") == std::string::npos);
	GN_CHECK_EQ(inner.discarded.size(), std::size_t{ 1 });
	GN_CHECK(inner.discarded[0].first.find("```ask") != std::string::npos);
	GN_CHECK(inner.discarded[0].first.find("入力が欠けたらどうする?") == std::string::npos);
	GN_CHECK_EQ(inner.discarded[0].second, std::string("ended-session"));
	GN_CHECK(warnings.any_contains("1 card(s) from the unanswered tail stored as discarded"));
}

GN_TEST("discards everything when the transcript has no user turn before the unanswered ask") {
	test::TempDir root;
	write_transcript(root, { environment_record({ lictor_directory(SESSION_ID) }), turn("assistant", ASK_TEXT) });
	FixtureSessions sessions(sessions::SessionEndState::ended("abandoned"));
	RecordingDistiller inner;
	test::Warnings warnings;
	distill::DistillationResult result;
	ingest_once(root, sessions, inner, warnings, result);

	GN_CHECK(inner.distilled.empty());
	GN_CHECK_EQ(inner.discarded.size(), std::size_t{ 1 });
	GN_CHECK_EQ(result.cards_created, 0);
}

GN_TEST("does not discard anything when Concordia cannot confirm the session ended") {
	test::TempDir root;
	write_transcript(root, { environment_record({ lictor_directory(SESSION_ID) }), turn("user", "次の選択をして"), turn("assistant", ASK_TEXT) });
	FixtureSessions sessions(sessions::SessionEndState::unknown("Concordia unreachable: ECONNREFUSED"));
	RecordingDistiller inner;
	test::Warnings warnings;
	distill::DistillationResult result;
	ingest_once(root, sessions, inner, warnings, result);

	GN_CHECK_EQ(inner.distilled.size(), std::size_t{ 1 });
	GN_CHECK(inner.distilled[0].find("```ask") != std::string::npos);
	GN_CHECK(inner.discarded.empty());
	GN_CHECK(warnings.any_contains("could not be confirmed as ended"));
}

GN_TEST("does not discard while the session is still live") {
	test::TempDir root;
	write_transcript(root, { environment_record({ lictor_directory(SESSION_ID) }), turn("user", "次の選択をして"), turn("assistant", ASK_TEXT) });
	FixtureSessions sessions(sessions::SessionEndState::live("active"));
	RecordingDistiller inner;
	test::Warnings warnings;
	distill::DistillationResult result;
	ingest_once(root, sessions, inner, warnings, result);

	GN_CHECK_EQ(inner.distilled.size(), std::size_t{ 1 });
	GN_CHECK(inner.discarded.empty());
	GN_CHECK(warnings.messages().empty());
}

GN_TEST("does not ask Concordia when the ask was answered") {
	test::TempDir root;
	write_transcript(root, {
		environment_record({ lictor_directory(SESSION_ID) }),
		turn("assistant", ASK_TEXT),
		turn("user", "A"),
		turn("assistant", "A で進めます。"),
	});
	FixtureSessions sessions(sessions::SessionEndState::ended("ended"));
	RecordingDistiller inner;
	test::Warnings warnings;
	distill::DistillationResult result;
	ingest_once(root, sessions, inner, warnings, result);

	GN_CHECK(sessions.lookups.empty());
	GN_CHECK(inner.discarded.empty());
}

GN_TEST("does not ask Concordia when the reader could not name the session") {
	test::TempDir root;
	write_transcript(root, { turn("user", "次の選択をして"), turn("assistant", ASK_TEXT) });
	FixtureSessions sessions(sessions::SessionEndState::ended("ended"));
	RecordingDistiller inner;
	test::Warnings warnings;
	distill::DistillationResult result;
	ingest_once(root, sessions, inner, warnings, result);

	GN_CHECK(sessions.lookups.empty());
	GN_CHECK_EQ(inner.distilled.size(), std::size_t{ 1 });
	GN_CHECK(inner.discarded.empty());
}

GN_TEST("reads the Lictor session directory from the environment record, never from message text") {
	test::TempDir root;
	write_transcript(root, { turn("user", "親セッション " + OTHER_ID + " から"), environment_record({ "/tmp/other", lictor_directory(SESSION_ID) }) });
	GN_CHECK(readers::probe_claude_concordia_session_id(root.file("session.jsonl")) == std::optional<std::string>(SESSION_ID));
}

GN_TEST("returns null when no environment record or more than one session is named") {
	test::TempDir none;
	write_transcript(none, { turn("user", OTHER_ID) });
	GN_CHECK(!readers::probe_claude_concordia_session_id(none.file("session.jsonl")).has_value());
	test::TempDir two;
	write_transcript(two, { environment_record({ lictor_directory(SESSION_ID) }), environment_record({ lictor_directory(OTHER_ID) }) });
	GN_CHECK(!readers::probe_claude_concordia_session_id(two.file("session.jsonl")).has_value());
}

GN_TEST_MAIN()
