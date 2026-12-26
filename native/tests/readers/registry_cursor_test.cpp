// Domain: source-readers
//test/readers/registry-cursor.test.ts の移植
#include <algorithm>

#include "../check.hpp"
#include "readers/batch.hpp"
#include "readers/cursor.hpp"
#include "readers/reader_error.hpp"
#include "readers/registry.hpp"
#include "reader_test_support.hpp"

GN_TEST("constructs all seven readers only from explicit factory inputs") {
	const std::string directory = gn::test::reader_fixture("");
	gn::readers::ReaderFactoryInputs inputs;
	inputs.memory_dir = directory;
	inputs.session_logs_dir = directory;
	inputs.channel_archives_dir = directory;
	inputs.review_dir = directory;
	inputs.memoria_base_url = "http://127.0.0.1:5180";
	inputs.claude_projects_dir = directory;
	inputs.codex_sessions_dir = directory;
	inputs.fetch = [](const std::string&, const portus::FetchRequest&) {
		portus::FetchResponse response;
		response.status = 200;
		response.body = R"({"items":[]})";
		return response;
	};
	const auto registry = gn::readers::create_reader_registry(inputs);

	std::vector<std::string> keys;
	for (const auto& entry : registry.entries()) keys.push_back(entry.first);
	GN_CHECK(keys == (std::vector<std::string>{"memory", "session-logs", "channel-archives", "review", "memoria", "claude-jsonl", "codex-jsonl"}));
	GN_CHECK_THROWS_WITH(gn::readers::create_source_reader("memory", {}), gn::readers::SourceReaderError, "not configured");
	GN_CHECK(gn::readers::is_source_name("claude-jsonl"));
}

GN_TEST("round-trips extended Tier 2 cursor state and accepts legacy position JSON") {
	using gn::readers::CursorPosition;
	gn::readers::ReaderCursor cursor;
	cursor.mtime_ms = 300;
	cursor.locator = "recent.jsonl";
	cursor.backfill = CursorPosition{ 100, "old.jsonl" };
	cursor.catch_up = gn::readers::CatchUp{ { 500, "newest.jsonl" }, { 400, "newer.jsonl" } };

	const auto round_trip = gn::readers::parse_reader_cursor("claude-jsonl", gn::readers::serialize_reader_cursor(cursor));
	GN_CHECK(round_trip == std::optional(cursor));
	const auto legacy = gn::readers::parse_reader_cursor("claude-jsonl", std::string(R"({"mtimeMs":300,"locator":"legacy.jsonl"})"));
	GN_CHECK(legacy == std::optional(gn::readers::cursor_from_position({ 300, "legacy.jsonl" })));
	GN_CHECK_THROWS_WITH(gn::readers::parse_reader_cursor("claude-jsonl", std::string("not-json")), gn::readers::SourceReaderError, "not valid JSON");
}

//--- C++ 版で足したもの ---

GN_TEST("skips unset sources and rejects blank ones and unregistered lookups") {
	gn::readers::ReaderFactoryInputs inputs;
	inputs.review_dir = gn::test::reader_fixture("");
	const auto registry = gn::readers::create_reader_registry(inputs);
	GN_CHECK_EQ(registry.size(), std::size_t{1});
	GN_CHECK_EQ(gn::readers::require_registered_reader(registry, "review").source(), std::string("review"));
	GN_CHECK_THROWS_WITH(gn::readers::require_registered_reader(registry, "memoria"), gn::readers::SourceReaderError,
		"[memoria] source is not configured");

	inputs.memory_dir = " \t";
	GN_CHECK_THROWS_WITH(gn::readers::create_reader_registry(inputs), gn::readers::SourceReaderError, "[memory] source is not configured");
}

GN_TEST("serializes the cursor exactly as JSON.stringify does") {
	gn::readers::ReaderCursor cursor;
	cursor.mtime_ms = 1700000000123.4568;	//double で表せる値 (Node も同じ綴りで書く)
	cursor.locator = "a/\xF0\x9F\x98\x80.jsonl";
	cursor.backfill = gn::readers::CursorPosition{ 5e-7, "old" };
	GN_CHECK_EQ(gn::readers::serialize_reader_cursor(cursor),
		std::string("{\"mtimeMs\":1700000000123.4568,\"locator\":\"a/\xF0\x9F\x98\x80.jsonl\",\"backfill\":{\"mtimeMs\":5e-7,\"locator\":\"old\"}}"));
}

GN_TEST("rejects cursor relations the Tier 2 batch cannot continue from") {
	gn::readers::ReaderCursor cursor;
	cursor.mtime_ms = 300;
	cursor.locator = "recent";
	cursor.backfill = gn::readers::CursorPosition{ 400, "newer-than-high" };
	GN_CHECK_THROWS_WITH(gn::readers::assert_cursor_for_source("claude-jsonl", cursor), gn::readers::SourceReaderError, "cursor is invalid");
	GN_CHECK_THROWS_WITH(gn::readers::parse_reader_cursor("memory", std::string(R"({"mtimeMs":-1,"locator":"x"})")),
		gn::readers::SourceReaderError, "cursor has an invalid position");
}

GN_TEST("orders locators by UTF-16 code units like JavaScript") {
	//U+E000 (BMP の私用領域) は UTF-8 のバイト順では 😀 (U+1F600) より前だが、UTF-16 では後ろ (サロゲート D83D < E000)
	GN_CHECK(gn::readers::compare_cursor_positions({ 1, "\xF0\x9F\x98\x80" }, { 1, "\xEE\x80\x80" }) < 0);
	GN_CHECK(gn::readers::compare_cursor_positions({ 1, "b" }, { 2, "a" }) < 0);
}

GN_TEST("a batch left at any point goes on from there: no document is lost or read twice") {
	using namespace gn::readers;
	for (const int tier : { 1, 2 }) {
		for (std::size_t part = 1; part < 7; ++part) {
			std::vector<SourceDocumentDescriptor> all;
			std::vector<std::string> read;
			std::optional<ReaderCursor> cursor;
			for (int round = 0; round < 60; ++round) {
				//読んでいる途中にも新しい文書が増える
				if (round % 3 == 0 && round < 30) {
					for (int i = 0; i < 4; ++i) {
						SourceDocumentDescriptor added;
						added.source = "claude-jsonl";
						added.tier = tier;
						added.locator = std::to_string(round) + "-" + std::to_string(i);
						added.mtime_ms = round * 10 + i;
						all.push_back(added);
					}
				}
				const auto batch = tier == 1 ? create_tier_one_batch("claude-jsonl", all, cursor)
					: create_tier_two_batch("claude-jsonl", all, cursor, round % 2 == 0 ? std::optional<double>(5) : std::nullopt);
				const std::size_t processed = std::min(part, batch.documents.size());
				for (std::size_t i = 0; i < processed; ++i) read.push_back(batch.documents[i].locator);
				if (processed == batch.documents.size()) cursor = batch.next_cursor;
				else cursor = cursor_after_part("claude-jsonl", tier, batch.documents, cursor, processed);
			}
			std::vector<std::string> expected;
			for (const auto& descriptor : all) expected.push_back(descriptor.locator);
			std::ranges::sort(expected);
			std::ranges::sort(read);
			GN_CHECK(read == expected);
		}
	}
	GN_CHECK_THROWS_WITH(cursor_after_part("memory", 1, {}, std::nullopt, 0), std::invalid_argument, "part of a batch");
}

GN_TEST_MAIN()
