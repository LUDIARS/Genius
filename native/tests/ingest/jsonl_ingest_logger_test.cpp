// Domain: ingest-pipeline
//logs/ingest.jsonl の logger (test/ingest/jsonl-ingest-logger.test.ts の移植)
#include <atomic>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "ingest/ingest_fakes.hpp"
#include "ingest/jsonl_ingest_logger.hpp"
#include "json/parse.hpp"
#include "temp_dir.hpp"

using namespace gn::ingest;

namespace {

IngestLogEntry entry(const std::string& event) {
	return {
		.at = "2026-01-01T00:00:00.000Z",
		.run_id = "run-1",
		.source = "memory",
		.event = event,
		.reason = std::nullopt,
		.totals = {},
		.source_ref = std::nullopt,
		.error_kind = std::nullopt,
		.elegantia = std::nullopt,
	};
}

std::vector<std::string> lines_of(const std::string& path) {
	std::ifstream in(path);
	std::vector<std::string> lines;
	for (std::string line; std::getline(in, line);) lines.push_back(line);
	return lines;
}

std::string event_of(const std::string& line) { return gn::json::parse(line).find("event")->as_string(); }

}

GN_TEST("appends entries as one JSON line each") {
	gn::test::TempDir dir;
	const std::string path = (dir.path() / "logs" / "ingest.jsonl").string();
	{
		JsonlIngestLogger logger(path);
		logger.append(entry("run-started"));
		logger.append(entry("run-completed"));
	}
	const auto lines = lines_of(path);
	GN_CHECK_EQ(lines.size(), std::size_t{ 2 });
	GN_CHECK_EQ(event_of(lines[0]), std::string("run-started"));
	GN_CHECK_EQ(event_of(lines[1]), std::string("run-completed"));
}

GN_TEST("times out a hung write, warns, and lets later appends proceed (Memoria #735)") {
	gn::test::TempDir dir;
	gn::test::Warnings warnings;
	auto release = std::make_shared<gn::test::Gate>();
	auto written = std::make_shared<std::vector<std::string>>();
	auto written_mutex = std::make_shared<std::mutex>();
	auto calls = std::make_shared<std::atomic<int>>(0);
	{
		JsonlIngestLogger logger(dir.file("ingest.jsonl"), {
			.append_timeout = std::chrono::milliseconds(50),
			.warning_sink = warnings.sink(),
			.write_line = [=](const std::string&, const std::string& line) {
				//劣化の間の追記をまねる: 開けるまで返らない
				if (calls->fetch_add(1) == 0) {
					release->wait();
					return;
				}
				const std::lock_guard lock(*written_mutex);
				written->push_back(line);
			},
		});

		logger.append(entry("document-started"));
		GN_CHECK(warnings.any_contains("timed out"));
		GN_CHECK(warnings.any_contains("dropped entry (document-started)"));

		logger.append(entry("document-completed"));
		{
			const std::lock_guard lock(*written_mutex);
			GN_CHECK_EQ(written->size(), std::size_t{ 1 });
			GN_CHECK_EQ(event_of(written->front()), std::string("document-completed"));
		}
	}
	//置き去りの書き込みを返す (logger を壊した後なので警告は出ない)
	release->open();
	GN_CHECK_EQ(warnings.messages().size(), std::size_t{ 1 });
}

GN_TEST("drops a failing write with a warning instead of throwing") {
	gn::test::TempDir dir;
	gn::test::Warnings warnings;
	JsonlIngestLogger logger(dir.file("ingest.jsonl"), {
		.append_timeout = std::chrono::milliseconds(5000),
		.warning_sink = warnings.sink(),
		.write_line = [](const std::string&, const std::string&) { throw std::runtime_error("disk detached"); },
	});
	logger.append(entry("document-failed"));
	GN_CHECK(warnings.any_contains("dropped entry (document-failed)"));
	//型の名前だけを出し、例外の文面は出さない
	GN_CHECK(!warnings.any_contains("disk detached"));
}

GN_TEST("reports a timed-out write that fails later while the logger is alive") {
	gn::test::TempDir dir;
	gn::test::Warnings warnings;
	auto release = std::make_shared<gn::test::Gate>();
	JsonlIngestLogger logger(dir.file("ingest.jsonl"), {
		.append_timeout = std::chrono::milliseconds(50),
		.warning_sink = warnings.sink(),
		.write_line = [release](const std::string&, const std::string&) {
			release->wait();
			throw std::runtime_error("late failure");
		},
	});
	logger.append(entry("document-started"));
	release->open();
	gn::test::wait_until([&] { return warnings.any_contains("Ingest log append failed after timeout (document-started)"); });
}

GN_TEST("rejects a non-positive append timeout") {
	GN_CHECK_THROWS_WITH(JsonlIngestLogger("x.jsonl", { .append_timeout = std::chrono::milliseconds(0), .warning_sink = {}, .write_line = {} }),
		std::invalid_argument, "append timeout must be positive");
}

GN_TEST_MAIN()
