// Domain: source-readers
//test/readers/jsonl-readers.test.ts の移植 (Tier 2 の JSONL リーダ)
#include <string>
#include <variant>
#include <vector>

#include "../check.hpp"
#include "../temp_dir.hpp"
#include "reader_test_support.hpp"
#include "readers/claude_jsonl_reader.hpp"
#include "readers/codex_jsonl_reader.hpp"
#include "readers/reader_error.hpp"

namespace {

using gn::readers::ClaudeJsonlReader;
using gn::readers::ListDocumentsOptions;
using gn::readers::ReaderCursor;
using gn::readers::SourceDocumentBatch;

constexpr long long MTIME_BASE = 1'700'000'000'000;

std::string collect_streaming_content(const gn::readers::SourceDocumentContent& content) {
	const auto* factory = std::get_if<gn::readers::ContentStreamFactory>(&content);
	if (factory == nullptr) throw gn::test::Failure("Tier 2 content unexpectedly materialized to a string");
	std::string result;
	auto stream = (*factory)();
	while (auto chunk = stream->next()) result += *chunk;
	return result;
}

std::vector<std::string> locators(const SourceDocumentBatch& batch) {
	std::vector<std::string> out;
	for (const auto& descriptor : batch.documents) out.push_back(descriptor.locator);
	return out;
}

const ReaderCursor& required_cursor(const SourceDocumentBatch& batch) {
	if (!batch.next_cursor) throw gn::test::Failure("test batch did not produce a cursor");
	return *batch.next_cursor;
}

void write_synthetic_session(const std::filesystem::path& directory, int index, long long mtime_ms) {
	const auto path = directory / ("session-" + std::to_string(index) + ".jsonl");
	gn::test::write_text(path, "{\"type\":\"user\",\"message\":{\"role\":\"user\",\"content\":\"synthetic message " + std::to_string(index) + "\"}}\n");
	gn::test::set_mtime_ms(path, mtime_ms);
}

void seed_synthetic_sessions(const std::filesystem::path& directory, std::initializer_list<int> indices) {
	for (const int index : indices) write_synthetic_session(directory, index, MTIME_BASE + index * 1'000LL);
}

ListDocumentsOptions budget(double files) { return { files }; }

bool contains(const std::string& haystack, const std::string& needle) { return haystack.find(needle) != std::string::npos; }

using Locators = std::vector<std::string>;

}

GN_TEST("streams Claude transcripts lazily and can replay them for retries") {
	ClaudeJsonlReader reader(gn::test::reader_fixture("claude"));
	const auto batch = reader.list_documents(std::nullopt, budget(1));
	const auto document = reader.read_document(batch.documents.at(0));

	GN_CHECK(std::holds_alternative<gn::readers::ContentStreamFactory>(document.content));
	const auto first_pass = collect_streaming_content(document.content);
	const auto retry_pass = collect_streaming_content(document.content);

	GN_CHECK_EQ(first_pass, retry_pass);
	GN_CHECK(contains(first_pass, "[system]\nFollow the repository rules."));
	GN_CHECK(contains(first_pass, "[user]\nHow should missing input be handled?"));
	GN_CHECK(contains(first_pass, "[assistant]\nFail explicitly"));
}

GN_TEST("streams Codex response_item messages") {
	gn::readers::CodexJsonlReader reader(gn::test::reader_fixture("codex"));
	const auto batch = reader.list_documents(std::nullopt, budget(1));
	const auto document = reader.read_document(batch.documents.at(0));
	const auto content = collect_streaming_content(document.content);

	GN_CHECK(contains(content, "[user]\nChoose a traversal strategy."));
	GN_CHECK(contains(content, "[assistant]\nUse asynchronous bounded traversal."));
	GN_CHECK(!contains(content, "session_meta"));
}

GN_TEST("reports malformed JSON with its line number while streaming") {
	ClaudeJsonlReader reader(gn::test::reader_fixture("malformed-jsonl"));
	const auto batch = reader.list_documents(std::nullopt, budget(1));
	const auto document = reader.read_document(batch.documents.at(0));

	GN_CHECK_THROWS_WITH(collect_streaming_content(document.content), gn::readers::SourceReaderError, "line 2");
}

GN_TEST("enforces budget and drains new catch-up plus old backfill without losing files") {
	gn::test::TempDir directory;
	seed_synthetic_sessions(directory.path(), { 1, 2, 3, 4, 5 });
	ClaudeJsonlReader reader(directory.path().string());

	const auto first = reader.list_documents(std::nullopt, budget(2));
	GN_CHECK(locators(first) == (Locators{ "session-5.jsonl", "session-4.jsonl" }));

	const auto second = reader.list_documents(required_cursor(first), budget(2));
	GN_CHECK(locators(second) == (Locators{ "session-3.jsonl", "session-2.jsonl" }));

	seed_synthetic_sessions(directory.path(), { 7, 6 });

	const auto new_head = reader.list_documents(required_cursor(second), budget(1));
	GN_CHECK(locators(new_head) == (Locators{ "session-7.jsonl" }));
	GN_CHECK(required_cursor(new_head).catch_up.has_value());

	//追いつきの最中に来たものは次の波へ回す (失わない・古い残りの後ろに mtime の順を崩して足さない)
	seed_synthetic_sessions(directory.path(), { 8 });

	const auto new_tail = reader.list_documents(required_cursor(new_head), budget(1));
	GN_CHECK(locators(new_tail) == (Locators{ "session-6.jsonl" }));
	GN_CHECK(!required_cursor(new_tail).catch_up.has_value());

	const auto next_arrival = reader.list_documents(required_cursor(new_tail), budget(1));
	GN_CHECK(locators(next_arrival) == (Locators{ "session-8.jsonl" }));

	const auto final_backfill = reader.list_documents(required_cursor(next_arrival), budget(2));
	GN_CHECK(locators(final_backfill) == (Locators{ "session-1.jsonl" }));

	const auto complete = reader.list_documents(required_cursor(final_backfill), budget(2));
	GN_CHECK(complete.documents.empty());
}

GN_TEST("uses locator as a deterministic tie-break and rejects a non-positive budget") {
	gn::test::TempDir directory;
	write_synthetic_session(directory.path(), 1, MTIME_BASE);
	write_synthetic_session(directory.path(), 2, MTIME_BASE);
	ClaudeJsonlReader reader(directory.path().string());

	const auto batch = reader.list_documents(std::nullopt, budget(1));
	GN_CHECK(locators(batch) == (Locators{ "session-2.jsonl" }));
	GN_CHECK_THROWS_WITH(reader.list_documents(std::nullopt, budget(0)), gn::readers::SourceReaderError, "positive integer");
}

GN_TEST("processes every unread file in one batch when no budget is given") {
	//Tier 2 の上限無しの経路 (spec/feature/operations.md §6): budget が無いのは「上限なし」で、エラーでも隠れた既定値でもない
	gn::test::TempDir directory;
	seed_synthetic_sessions(directory.path(), { 1, 2, 3, 4, 5 });
	ClaudeJsonlReader reader(directory.path().string());

	const auto initial = reader.list_documents(std::nullopt);
	GN_CHECK(locators(initial) == (Locators{ "session-5.jsonl", "session-4.jsonl", "session-3.jsonl", "session-2.jsonl", "session-1.jsonl" }));

	//新しく来た後の増分の run も一度に全部読む
	seed_synthetic_sessions(directory.path(), { 7, 6 });
	const auto incremental = reader.list_documents(required_cursor(initial));
	GN_CHECK(locators(incremental) == (Locators{ "session-7.jsonl", "session-6.jsonl" }));

	const auto drained = reader.list_documents(required_cursor(incremental));
	GN_CHECK(drained.documents.empty());
}

GN_TEST("drains a catch-up left by an earlier budgeted run before going unbounded") {
	//--budget-files N で動かしていた環境の上げ方: 保存された cursor に追いつきの範囲が残っていることがある。
	//上限無しの run はまずその範囲を済ませ (バッチは mtime の降順のまま)、それから残りの backlog を読む。読み飛ばし・二度読みは無い
	gn::test::TempDir directory;
	seed_synthetic_sessions(directory.path(), { 1, 2, 3, 4, 5 });
	ClaudeJsonlReader reader(directory.path().string());

	const auto budgeted = reader.list_documents(std::nullopt, budget(2));
	GN_CHECK(locators(budgeted) == (Locators{ "session-5.jsonl", "session-4.jsonl" }));

	seed_synthetic_sessions(directory.path(), { 7, 6 });
	const auto partial = reader.list_documents(required_cursor(budgeted), budget(1));
	GN_CHECK(locators(partial) == (Locators{ "session-7.jsonl" }));
	GN_CHECK(required_cursor(partial).catch_up.has_value());

	const auto catch_up = reader.list_documents(required_cursor(partial));
	GN_CHECK(locators(catch_up) == (Locators{ "session-6.jsonl" }));
	GN_CHECK(!required_cursor(catch_up).catch_up.has_value());

	const auto backfill = reader.list_documents(required_cursor(catch_up));
	GN_CHECK(locators(backfill) == (Locators{ "session-3.jsonl", "session-2.jsonl", "session-1.jsonl" }));

	const auto complete = reader.list_documents(required_cursor(backfill));
	GN_CHECK(complete.documents.empty());
}

//--- C++ 版で足したもの ---

GN_TEST("reads the Concordia session id only from a Lictor environment record") {
	gn::test::TempDir directory;
	const std::string environment =
		"{\"type\":\"attachment\",\"attachment\":{\"type\":\"environment\",\"snapshot\":{\"additionalWorkingDirectories\":"
		"[\"C:\\\\work\\\\Lictor\\\\Sessions\\\\LICTOR-0123ABCD-0000-4000-8000-00000000BEEF\\\\\"]}}}\n";
	gn::test::write_text(directory.path() / "a.jsonl", environment + "{\"type\":\"user\",\"message\":\"mentions lictor-ffffffff-0000-4000-8000-000000000000\"}\n");
	ClaudeJsonlReader reader(directory.path().string());
	const auto batch = reader.list_documents(std::nullopt);
	const auto document = reader.read_document(batch.documents.at(0));
	GN_CHECK(*document.metadata.find("concordiaSessionId") == gn::json::Value("lictor-0123abcd-0000-4000-8000-00000000beef"));
	GN_CHECK(reader.concordia_session_id_for("a.jsonl") == std::optional<std::string>("lictor-0123abcd-0000-4000-8000-00000000beef"));
	GN_CHECK(document.title == std::optional<std::string>("a"));
}

GN_TEST("splits lines like Node readline, including a lone carriage return") {
	gn::test::TempDir directory;
	gn::test::write_text(directory.path() / "cr.jsonl",
		"\xEF\xBB\xBF{\"role\":\"user\",\"content\":\"one\"}\r{\"role\":\"assistant\",\"content\":\"two\"}\r\n\r\n{\"role\":\"system\",\"content\":\"three\"}");
	gn::readers::CodexJsonlReader reader(directory.path().string());
	const auto batch = reader.list_documents(std::nullopt);
	const auto document = reader.read_document(batch.documents.at(0));
	GN_CHECK_EQ(collect_streaming_content(document.content), std::string("[user]\none\n[assistant]\ntwo\n[system]\nthree\n"));
	GN_CHECK(document.metadata.find("concordiaSessionId")->is_null());
}

GN_TEST_MAIN()
