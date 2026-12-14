//test/readers/registry-cursor.test.ts の移植 (cursor の部分。registry は W2c で Memoria と一緒に移す)
#include "../check.hpp"
#include "readers/cursor.hpp"
#include "readers/reader_error.hpp"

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

GN_TEST_MAIN()
