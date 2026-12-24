// Domain: ingest-pipeline
//test/ingest/failure-classification.test.ts の移植
//  C++ の例外はスタックを持たないので、TS 版の「スタックの先頭のフレーム (ファイル名:行:列)」は確かめない (4.6)。
//  かわりに型の名前と入れ子の例外 (std::throw_with_nested) の型の名前を見る
#include <stdexcept>
#include <string>
#include <system_error>

#include "check.hpp"
#include "distill/distill_errors.hpp"
#include "distill/schema_issue.hpp"
#include "ingest/failure_classification.hpp"
#include "readers/reader_error.hpp"
#include "text/js_string.hpp"

namespace {

using gn::ingest::ClassifiedIngestError;
using gn::ingest::classify_ingest_error;

const std::string SECRET_BODY = "SECRET-DOCUMENT-BODY";

template <class E>
ClassifiedIngestError classify(const E& error) { return classify_ingest_error(std::make_exception_ptr(error)); }

bool contains(const std::string& s, const std::string& needle) { return s.find(needle) != std::string::npos; }

}

GN_TEST("keeps the managed message of a distillation backend failure") {
	const auto classified = classify(gn::distill::DistillationBackendError("Claude CLI failed (code=1, signal=null); stderr withheld"));
	GN_CHECK(classified == (ClassifiedIngestError{ "processing-failed", "Claude CLI failed (code=1, signal=null); stderr withheld" }));
}

GN_TEST("keeps the bounded summary of a distillation output failure") {
	const auto classified = classify(gn::distill::DistillationOutputError(
		"Distillation returned invalid JSON after 3 attempts: SyntaxError(position 4) | ZodError(cards.0.category: invalid_enum_value)"));
	GN_CHECK_EQ(classified.kind, std::string("distillation-output-invalid"));
	GN_CHECK(contains(classified.message, "after 3 attempts"));
}

GN_TEST("keeps the managed source reader message") {
	const auto classified = classify(gn::readers::SourceReaderError("review", "cannot read latest.json", { .locator = "a/latest.json" }));
	GN_CHECK(classified == (ClassifiedIngestError{ "source-read-failed", "[review] cannot read latest.json" }));
}

GN_TEST("redacts absolute paths from a managed message") {
	for (const std::string root : { "C:\\Users\\someone\\Ars\\Review", "/home/someone/ars/review" }) {
		const auto classified = classify(gn::readers::SourceReaderError("review", "cannot open source directory: " + root));
		//ユーザ名・ディレクトリの構成は落ちるが、どこを読もうとしたかは残る
		GN_CHECK(!contains(classified.message, "someone"));
		GN_CHECK(contains(classified.message, "cannot open source directory:"));
		const std::string tail = classified.message.substr(classified.message.rfind("…"));
		GN_CHECK(tail == "…/Review" || tail == "…/review");
	}
}

GN_TEST("describes an unknown error without transcribing its message") {
	std::exception_ptr error;
	try {
		try {
			throw std::range_error("boom");
		} catch (...) {
			std::throw_with_nested(std::runtime_error("distillation blew up on: " + SECRET_BODY));
		}
	} catch (...) {
		error = std::current_exception();
	}
	const auto classified = classify_ingest_error(error);
	GN_CHECK_EQ(classified.kind, std::string("processing-failed"));
	GN_CHECK(!contains(classified.message, SECRET_BODY));
	//診断できる: 型の名前 + 入れ子の例外の型の名前
	GN_CHECK(contains(classified.message, "runtime_error"));
	GN_CHECK(contains(classified.message, "cause=std::range_error"));
	GN_CHECK(!contains(classified.message, "/home/") && !contains(classified.message, "C:\\"));
}

GN_TEST("includes the system error code when present") {
	const auto classified = classify(std::system_error(std::make_error_code(std::errc::no_such_file_or_directory), "open failed"));
	GN_CHECK(contains(classified.message, "code=generic:2"));
	GN_CHECK(!contains(classified.message, "open failed"));
}

GN_TEST("truncates oversized managed messages") {
	const auto classified = classify(gn::distill::DistillationBackendError(std::string(500, 'x')));
	GN_CHECK(gn::text::utf16_length(classified.message) <= 301);
	GN_CHECK(classified.message.ends_with("…"));
}

//--- C++ 版で足したもの ---

GN_TEST("reads schema and validation failures as invalid distillation output without their text") {
	const auto schema = classify(gn::distill::SchemaError({ { { "cards", "0" }, "invalid_value", { gn::json::Value(SECRET_BODY) } } }));
	GN_CHECK_EQ(schema.kind, std::string("distillation-output-invalid"));
	GN_CHECK(!contains(schema.message, SECRET_BODY));
}

GN_TEST("classifies exceptions that are not std::exception") {
	const auto classified = classify_ingest_error(std::make_exception_ptr(42));
	GN_CHECK(classified == (ClassifiedIngestError{ "processing-failed", "unknown exception" }));
}

GN_TEST("redacts paths like the TS regular expressions") {
	using gn::ingest::redact_paths;
	GN_CHECK_EQ(redact_paths("open D:/data/x.db failed"), std::string("open …/x.db failed"));
	GN_CHECK_EQ(redact_paths("at C:\\ end"), std::string("at … end"));
	//ディレクトリを 1 段も持たない / は path とみなさない・前が語の文字なら見ない
	GN_CHECK_EQ(redact_paths("a/b and /x and ~/y/z"), std::string("a/b and /x and ~/y/z"));
	GN_CHECK_EQ(redact_paths("see /usr/lib/ now"), std::string("see …/lib now"));
	GN_CHECK_EQ(redact_paths("path=\"/var/log/app.log\""), std::string("path=\"…/app.log\""));
}

GN_TEST_MAIN()
