// Domain: source-readers
//test/readers/markdown-readers.test.ts の移植 (Tier 1 の Markdown リーダ)
#include "../check.hpp"
#include "../temp_dir.hpp"
#include "reader_test_support.hpp"
#include "readers/channel_archive_reader.hpp"
#include "readers/markdown.hpp"
#include "readers/memory_reader.hpp"
#include "readers/reader_error.hpp"
#include "readers/session_log_reader.hpp"

#include <filesystem>
#include <variant>

namespace {

using gn::json::Value;
using gn::readers::SourceReaderError;

const std::string& content_text(const gn::readers::SourceDocument& document) { return std::get<std::string>(document.content); }

bool contains(const std::string& haystack, const std::string& needle) { return haystack.find(needle) != std::string::npos; }

}

GN_TEST("parses memory frontmatter separately from the body") {
	gn::readers::MemoryReader reader(gn::test::reader_fixture("memory"));
	const auto batch = reader.list_documents(std::nullopt);

	GN_CHECK_EQ(batch.documents.size(), std::size_t{ 1 });
	const auto document = reader.read_document(batch.documents[0]);
	const auto* frontmatter = document.metadata.find("frontmatter");

	GN_CHECK(document.title == std::optional<std::string>("Prefer explicit failure"));
	GN_CHECK(contains(content_text(document), "When a required source is missing"));
	GN_CHECK(!contains(content_text(document), "confidence: 0.9"));
	GN_CHECK(*frontmatter->find("tags") == Value(Value::Array{ Value("reliability"), Value("ingestion") }));
	GN_CHECK(*frontmatter->find("confidence") == Value(0.9));

	const auto unchanged = reader.list_documents(batch.next_cursor);
	GN_CHECK(unchanged.documents.empty());
}

GN_TEST("parses one-level nested frontmatter objects (memory's metadata.type block)") {
	gn::test::TempDir directory;
	gn::test::write_text(directory.path() / "nested.md",
		"---\nname: prefer-explicit-failure\ndescription: fail fast on missing sources\nmetadata:\n  type: feedback\n---\n# Prefer explicit failure\n\nBody text.\n");
	gn::readers::MemoryReader reader(directory.path().string());
	const auto batch = reader.list_documents(std::nullopt);
	const auto document = reader.read_document(batch.documents.at(0));
	const auto* frontmatter = document.metadata.find("frontmatter");

	GN_CHECK(*frontmatter->find("name") == Value("prefer-explicit-failure"));
	auto expected = Value::object();
	expected.set("type", "feedback");
	GN_CHECK(*frontmatter->find("metadata") == expected);
}

GN_TEST("rejects nested frontmatter it cannot represent instead of flattening it") {
	using gn::readers::FrontmatterError;
	using gn::readers::parse_frontmatter;
	GN_CHECK_THROWS_WITH(parse_frontmatter("---\nmetadata:\n  a: 1\n    c: 2\n---\nbody\n"), FrontmatterError, "nests deeper than one level");
	GN_CHECK_THROWS_WITH(parse_frontmatter("---\nmetadata:\n  b:\n    c: 2\n---\nbody\n"), FrontmatterError, "no scalar value");
	GN_CHECK_THROWS_WITH(parse_frontmatter("---\nmetadata:\n  a: 1\n  a: 2\n---\nbody\n"), FrontmatterError, "nested key is duplicated");
	GN_CHECK_THROWS_WITH(parse_frontmatter("---\n__proto__: polluted\n---\nbody\n"), FrontmatterError, "reserved key");
}

GN_TEST("parses session-log headings without treating fenced Markdown as sections") {
	gn::readers::SessionLogReader reader(gn::test::reader_fixture("session-logs"));
	const auto batch = reader.list_documents(std::nullopt);
	const auto document = reader.read_document(batch.documents.at(0));
	const auto& sections = document.metadata.find("sections")->as_array();

	GN_CHECK(document.title == std::optional<std::string>("Session summary"));
	GN_CHECK_EQ(sections.size(), std::size_t{ 2 });
	GN_CHECK(*sections[0].find("heading") == Value("Session summary"));
	GN_CHECK(*sections[1].find("heading") == Value("Decision"));
	GN_CHECK(contains(content_text(document), "deterministic cursor"));
}

GN_TEST("reads channel archives as parsed Markdown documents") {
	gn::readers::ChannelArchiveReader reader(gn::test::reader_fixture("channel-archives"));
	const auto batch = reader.list_documents(std::nullopt);
	const auto document = reader.read_document(batch.documents.at(0));

	GN_CHECK_EQ(document.source_ref, std::string("channel-archives:archive.md"));
	GN_CHECK(document.title == std::optional<std::string>("Consultation"));
	GN_CHECK_EQ(document.metadata.find("sections")->as_array().size(), std::size_t{ 2 });
}

GN_TEST("fails explicitly for unavailable and malformed memory inputs") {
	gn::readers::MemoryReader missing((std::filesystem::temp_directory_path() / "genius-reader-does-not-exist").string());
	GN_CHECK_THROWS_WITH(missing.list_documents(std::nullopt), SourceReaderError, "source directory is unavailable");

	gn::test::TempDir directory;
	gn::test::write_text(directory.path() / "broken.md", "---\ntitle: broken\n# no closing fence\n");
	gn::readers::MemoryReader malformed(directory.path().string());
	const auto batch = malformed.list_documents(std::nullopt);
	GN_CHECK_THROWS_WITH(malformed.read_document(batch.documents.at(0)), SourceReaderError, "malformed");
}

//--- C++ 版で足したもの ---

GN_TEST("matches the JavaScript heading regex, backtracking included") {
	using gn::readers::parse_markdown_sections;
	//#  (空白 2 つ) は \s+ が 1 つを (.+?) に返して空の見出しになる。# (空白 1 つ) は見出しにならない
	const auto sections = parse_markdown_sections("#  \n# \n####### seven\n## spaced ##  \n# a\rb\n# x\xE2\x80\xA8y\n");
	GN_CHECK_EQ(sections.size(), std::size_t{ 2 });
	GN_CHECK(sections[0].heading == std::optional<std::string>(""));
	GN_CHECK_EQ(sections[0].content, std::string("# \n####### seven"));
	GN_CHECK(sections[1].heading == std::optional<std::string>("spaced"));
	GN_CHECK_EQ(sections[1].level, 2);
	//改行文字 (\r・U+2028) を挟む行は . が越えられないので見出しにならない
	GN_CHECK_EQ(sections[1].content, std::string("# a\rb\n# x\xE2\x80\xA8y"));
}

GN_TEST("parses frontmatter scalars with JavaScript Number semantics and key order") {
	const auto parsed = gn::readers::parse_frontmatter("---\nb: 0x1F\n10: x\n2: 1e21\na: [1, two, 'three']\nq: \"\nn: ~\n---\nbody");
	const auto& members = parsed.attributes.members();
	GN_CHECK_EQ(members.size(), std::size_t{ 6 });
	//配列 index の key ("2" "10") は数の昇順で先頭に来る (JS のオブジェクトと同じ)
	GN_CHECK_EQ(members[0].key, std::string("2"));
	GN_CHECK_EQ(members[1].key, std::string("10"));
	GN_CHECK(members[0].value == Value(1e21));
	GN_CHECK(*parsed.attributes.find("b") == Value(31.0));
	GN_CHECK(*parsed.attributes.find("a") == Value(Value::Array{ Value(1.0), Value("two"), Value("three") }));
	GN_CHECK(*parsed.attributes.find("q") == Value(""));
	GN_CHECK(parsed.attributes.find("n")->is_null());
	GN_CHECK_EQ(parsed.body, std::string("body"));
}

GN_TEST("refuses an inline list that nests without end instead of running out of stack") {
	const auto nested = [](std::size_t depth) { return "---\na: " + std::string(depth, '[') + std::string(depth, ']') + "\n---\nbody"; };
	GN_CHECK(gn::readers::parse_frontmatter(nested(32)).attributes.find("a")->is_array());
	GN_CHECK_THROWS_WITH(gn::readers::parse_frontmatter(nested(33)), gn::readers::FrontmatterError, "nests too deeply");
	GN_CHECK_THROWS_WITH(gn::readers::parse_frontmatter(nested(100'000)), gn::readers::FrontmatterError, "nests too deeply");
}

GN_TEST_MAIN()
