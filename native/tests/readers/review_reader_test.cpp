// Domain: source-readers
//test/readers/review-reader.test.ts の移植
#include "../check.hpp"
#include "../temp_dir.hpp"
#include "reader_test_support.hpp"
#include "readers/reader_error.hpp"
#include "readers/review_reader.hpp"

#include <variant>

namespace {

std::vector<std::string> locators(const gn::readers::SourceDocumentBatch& batch) {
	std::vector<std::string> out;
	for (const auto& document : batch.documents) out.push_back(document.locator);
	return out;
}

bool contains(const std::string& haystack, const std::string& needle) { return haystack.find(needle) != std::string::npos; }

}

GN_TEST("uses each project latest.json to select its current Markdown artifacts") {
	gn::readers::ReviewReader reader(gn::test::reader_fixture("review"));
	const auto batch = reader.list_documents(std::nullopt);

	GN_CHECK(locators(batch) == std::vector<std::string>{ "project-a/2026-07-01/REVIEW.md" });
	const auto document = reader.read_document(batch.documents.at(0));
	const auto& content = std::get<std::string>(document.content);

	GN_CHECK(document.title == std::optional<std::string>("Project A review"));
	GN_CHECK(contains(content, "\"weighted_score\": \"B\""));
	GN_CHECK(contains(content, "bounded asynchronous traversal"));
	GN_CHECK(!contains(content, "historical report"));
}

GN_TEST("fails when latest.json is malformed") {
	gn::test::TempDir root;
	gn::test::write_text(root.path() / "project" / "latest.json", "not-json");
	GN_CHECK_THROWS_WITH(gn::readers::ReviewReader(root.path().string()).list_documents(std::nullopt),
		gn::readers::SourceReaderError, "latest.json is malformed");
}

GN_TEST("skips projects whose latest directory has no Markdown (daily format_version 2 output)") {
	//日次差分レビューは review.json だけを書く。throw すると review ソースが毎 run 失敗する (Memoria #696)
	gn::test::TempDir root;
	gn::test::write_text(root.path() / "daily-only" / "latest.json", "{\"date\":\"2026-08-01\"}");
	gn::test::write_text(root.path() / "daily-only" / "2026-08-01" / "review.json", "{}");
	gn::test::write_text(root.path() / "full" / "latest.json", "{\"date\":\"2026-07-01\",\"repo\":\"LUDIARS/full\"}");
	gn::test::write_text(root.path() / "full" / "2026-07-01" / "REVIEW.md", "# Full review");

	const auto batch = gn::readers::ReviewReader(root.path().string()).list_documents(std::nullopt);
	GN_CHECK(locators(batch) == std::vector<std::string>{ "full/2026-07-01/REVIEW.md" });
}

GN_TEST("skips a project whose latest.json points at a pruned date directory") {
	//日付ディレクトリが整理済みなのは「読むものが無い」であってエラーではない
	gn::test::TempDir root;
	gn::test::write_text(root.path() / "pruned" / "latest.json", "{\"date\":\"2026-01-01\"}");
	gn::test::write_text(root.path() / "full" / "latest.json", "{\"date\":\"2026-07-01\"}");
	gn::test::write_text(root.path() / "full" / "2026-07-01" / "REVIEW.md", "# Full review");

	const auto batch = gn::readers::ReviewReader(root.path().string()).list_documents(std::nullopt);
	GN_CHECK(locators(batch) == std::vector<std::string>{ "full/2026-07-01/REVIEW.md" });
}

//--- C++ 版で足したもの ---

GN_TEST("fails when latest.json points at a file instead of a directory") {
	//「無い」ではなく「ディレクトリでない」は設定の誤りなので読み飛ばさない (TS も cause が無いので throw する)
	gn::test::TempDir root;
	gn::test::write_text(root.path() / "odd" / "latest.json", "{\"date\":\"2026-07-01\"}");
	gn::test::write_text(root.path() / "odd" / "2026-07-01", "not a directory");
	GN_CHECK_THROWS_WITH(gn::readers::ReviewReader(root.path().string()).list_documents(std::nullopt),
		gn::readers::SourceReaderError, "source path is not a directory");
}

GN_TEST_MAIN()
