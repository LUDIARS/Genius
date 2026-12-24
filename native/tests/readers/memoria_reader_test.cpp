// Domain: source-readers
//test/readers/memoria-reader.test.ts の移植
//  fetch は差し替える (Node 版の fetchImplementation と同じ)。now は「2026 年 7 月 17 日」: UTC の 0 時なので
//  どのタイムゾーンでもローカル時刻の 7 月に入る (Node 版は new Date(2026, 6, 17) = ローカルの 0 時)
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "../check.hpp"
#include "config/errors.hpp"
#include "json/stringify.hpp"
#include "readers/memoria_reader.hpp"
#include "readers/reader_error.hpp"

namespace {

using gn::readers::MemoriaReader;
using gn::readers::MemoriaReaderOptions;
using gn::readers::SourceReaderError;

constexpr const char* BASE = "http://127.0.0.1:5180";
constexpr std::int64_t JULY_17_2026 = 1784246400000LL;	//2026-07-17T00:00:00.000Z

portus::FetchResponse json_response(const std::string& body, int status = 200) {
	portus::FetchResponse response;
	response.status = status;
	response.body = body;
	return response;
}

//base を除いた "/api/..." の部分
std::string endpoint_of(const std::string& url) {
	if (url.rfind(BASE, 0) != 0) throw gn::test::Failure("unexpected base: " + url);
	return url.substr(std::string(BASE).size());
}

std::string content_of(const gn::readers::SourceDocument& document) {
	return std::get<std::string>(document.content);
}

std::vector<std::string> locators_of(const gn::readers::SourceDocumentBatch& batch) {
	std::vector<std::string> locators;
	for (const auto& descriptor : batch.documents) locators.push_back(descriptor.locator);
	return locators;
}

MemoriaReaderOptions july_options(const std::string& start_month) {
	MemoriaReaderOptions options;
	options.diary_history_start_month = start_month;
	options.now = [] { return JULY_17_2026; };
	options.warning_sink = [](const std::string&) {};
	return options;
}

//Tabula が local で notes が 0 件の Memoria。該当しない endpoint なら nullopt
std::optional<portus::FetchResponse> empty_local_tabula(const std::string& endpoint) {
	if (endpoint == "/api/tabula") return json_response(R"({"url":"https://tabula.invalid/","mode":"local"})");
	if (endpoint.rfind("/api/tabula/pages?", 0) == 0) return json_response(R"({"items":[],"nextOffset":null})");
	return std::nullopt;
}

}

GN_TEST("lists diary, local Tabula notes, and tasks using GET only and reads their content") {
	struct Request {
		std::string url;
		std::string method;
		bool return_redirects;
		int timeout_ms;
	};
	std::vector<Request> requests;
	const std::map<std::string, std::string> responses = {
		{"/api/diary?month=2026-07", R"({"month":"2026-07","items":[{"date":"2026-07-01","updated_at":"2026-07-01T01:00:00.000Z"}]})"},
		{"/api/tabula", R"({"url":"https://tabula.invalid/","mode":"local"})"},
		{"/api/tabula/pages?offset=0", R"({"items":[{"id":"note-1","title":"Reader note","ownerName":"me","updatedAt":"2026-07-02T01:00:00.000Z"}],"nextOffset":null})"},
		{"/api/tasks?limit=200&offset=0&kind=all",
			R"({"items":[{"id":7,"title":"Reader task","details":"Keep the integration read-only.","updated_at":"2026-07-03T01:00:00.000Z"}]})"},
		{"/api/diary/2026-07-01", R"({"date":"2026-07-01","summary":"Used explicit failure for malformed input."})"},
		{"/api/tabula/pages/note-1", R"({"document":{"title":"Reader note","html":"<p>Stream large transcript files.</p>"}})"},
	};
	MemoriaReader reader(BASE, [&](const std::string& url, const portus::FetchRequest& request) {
		requests.push_back({url, request.method, request.return_redirects, request.timeout_ms});
		const auto found = responses.find(endpoint_of(url));
		return found == responses.end() ? json_response(R"({"error":"unexpected endpoint"})", 404) : json_response(found->second);
	}, july_options("2026-07"));

	const auto batch = reader.list_documents(std::nullopt);
	GN_CHECK(locators_of(batch) == (std::vector<std::string>{"diary/2026-07-01", "notes/note-1", "tasks/7"}));

	std::vector<gn::readers::SourceDocument> documents;
	for (const auto& descriptor : batch.documents) documents.push_back(reader.read_document(descriptor));
	GN_CHECK(content_of(documents[0]).find("explicit failure") != std::string::npos);
	GN_CHECK(content_of(documents[1]).find("Stream large transcript files") != std::string::npos);
	GN_CHECK_EQ(documents[1].title.value(), std::string("Reader note"));
	GN_CHECK_EQ(gn::json::stringify(documents[1].metadata), std::string(R"({"resource":"notes"})"));
	GN_CHECK(content_of(documents[2]).find("Keep the integration read-only") != std::string::npos);
	for (const auto& request : requests) {
		GN_CHECK_EQ(request.method, std::string("GET"));
		//Node 版の redirect: "error" と AbortSignal.timeout に当たるもの
		GN_CHECK(!request.return_redirects);
		GN_CHECK_EQ(request.timeout_ms, 30000);
		GN_CHECK(request.url.find("/api/tasks/7") == std::string::npos);
	}
}

GN_TEST("enumerates diary history across months and detects a late edit through the cursor") {
	std::string june_updated_at = "2026-06-15T01:00:00.000Z";
	std::vector<std::string> requested_months;
	MemoriaReader reader(BASE, [&](const std::string& url, const portus::FetchRequest&) {
		const std::string endpoint = endpoint_of(url);
		const std::string diary = "/api/diary?month=";
		if (endpoint.rfind(diary, 0) == 0) {
			const std::string month = endpoint.substr(diary.size());
			requested_months.push_back(month);
			if (month == "2026-06") {
				return json_response(R"({"month":"2026-06","items":[{"date":"2026-06-15","updated_at":")" + june_updated_at + R"("}]})");
			}
			if (month == "2026-07") {
				return json_response(R"({"month":"2026-07","items":[{"date":"2026-07-02","updated_at":"2026-07-02T01:00:00.000Z"}]})");
			}
			return json_response(R"({"error":"unexpected month"})", 404);
		}
		if (const auto tabula = empty_local_tabula(endpoint)) return *tabula;
		if (endpoint.rfind("/api/tasks?", 0) == 0) return json_response(R"({"items":[]})");
		return json_response(R"({"error":"unexpected endpoint"})", 404);
	}, july_options("2026-06"));

	const auto initial = reader.list_documents(std::nullopt);
	GN_CHECK(locators_of(initial) == (std::vector<std::string>{"diary/2026-06-15", "diary/2026-07-02"}));
	GN_CHECK(initial.next_cursor.has_value());
	GN_CHECK(requested_months == (std::vector<std::string>{"2026-06", "2026-07"}));

	june_updated_at = "2026-07-03T01:00:00.000Z";
	requested_months.clear();
	const auto incremental = reader.list_documents(initial.next_cursor);
	GN_CHECK(locators_of(incremental) == (std::vector<std::string>{"diary/2026-06-15"}));
	GN_CHECK(incremental.next_cursor.has_value());
	GN_CHECK_EQ(incremental.next_cursor->locator, std::string("diary/2026-06-15"));
	GN_CHECK(requested_months == (std::vector<std::string>{"2026-06", "2026-07"}));
}

GN_TEST("fails explicitly for HTTP errors and malformed list responses") {
	MemoriaReader unavailable(BASE, [](const std::string&, const portus::FetchRequest&) { return json_response("unavailable", 503); });
	GN_CHECK_THROWS_WITH(unavailable.list_documents(std::nullopt), SourceReaderError, "returned HTTP 503");

	MemoriaReader malformed(BASE, [](const std::string&, const portus::FetchRequest&) { return json_response(R"({"items":"not-an-array"})"); });
	GN_CHECK_THROWS_WITH(malformed.list_documents(std::nullopt), SourceReaderError, "diary response");
}

GN_TEST("rejects external URLs and times out stalled requests") {
	GN_CHECK_THROWS_WITH(MemoriaReader("https://memoria.invalid"), gn::config::ConfigError, "loopback host");

	MemoriaReaderOptions options;
	options.timeout_ms = 10;
	MemoriaReader stalled(BASE, [](const std::string&, const portus::FetchRequest& request) -> portus::FetchResponse {
		if (request.timeout_ms != 10) throw gn::test::Failure("test fetch expected the 10 ms timeout");
		throw portus::FetchError("timed out");
	}, options);
	GN_CHECK_THROWS_WITH(stalled.list_documents(std::nullopt), SourceReaderError, "Memoria GET failed");
}

//--- C++ 版で足したもの ---

#ifndef _WIN32
GN_TEST("times out a real stalled loopback server through Portus") {
	//listen だけして accept も応答もしないソケット (カーネルが接続だけ受ける)
	const int server = ::socket(AF_INET, SOCK_STREAM, 0);
	GN_CHECK(server >= 0);
	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	address.sin_port = 0;
	// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): ソケット API は sockaddr* で受け取る (§C2.5)
	GN_CHECK_EQ(::bind(server, reinterpret_cast<sockaddr*>(&address), sizeof address), 0);
	GN_CHECK_EQ(::listen(server, 4), 0);
	socklen_t length = sizeof address;
	// NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): ソケット API は sockaddr* で受け取る (§C2.5)
	GN_CHECK_EQ(::getsockname(server, reinterpret_cast<sockaddr*>(&address), &length), 0);
	const std::string base = "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port));

	MemoriaReaderOptions options;
	options.timeout_ms = 50;
	MemoriaReader stalled(base, {}, options);
	GN_CHECK_THROWS_WITH(stalled.list_documents(std::nullopt), SourceReaderError, "Memoria GET failed: /api/diary?month=1970-01");
	::close(server);
}
#endif

GN_TEST("treats redirects, a BOM, and malformed JSON like Response.json does") {
	//return_redirects が false なので Portus は 3xx を FetchError にする (Node 版の redirect: "error" の TypeError)
	MemoriaReader redirected(BASE, [](const std::string&, const portus::FetchRequest& request) -> portus::FetchResponse {
		if (request.return_redirects) throw gn::test::Failure("redirects must not be returned");
		throw portus::FetchError("redirect response");
	});
	GN_CHECK_THROWS_WITH(redirected.list_documents(std::nullopt), SourceReaderError, "Memoria GET failed: /api/diary?month=1970-01");

	MemoriaReader broken(BASE, [](const std::string&, const portus::FetchRequest&) { return json_response("{\"month\":"); });
	GN_CHECK_THROWS_WITH(broken.list_documents(std::nullopt), SourceReaderError, "Memoria GET /api/diary?month=");

	MemoriaReader with_bom(BASE, [](const std::string& url, const portus::FetchRequest&) {
		const std::string endpoint = endpoint_of(url);
		if (endpoint == "/api/diary?month=2026-07") return json_response("\xEF\xBB\xBF{\"month\":\"2026-07\",\"items\":[]}");
		if (const auto tabula = empty_local_tabula(endpoint)) return *tabula;
		return json_response(R"({"items":[]})");
	}, july_options("2026-07"));
	GN_CHECK(with_bom.list_documents(std::nullopt).documents.empty());
}

GN_TEST("pages through tasks, encodes ids, and rejects repeated ids") {
	std::vector<std::string> task_requests;
	auto fetch_with_pages = [&](bool repeat) {
		return [&, repeat](const std::string& url, const portus::FetchRequest&) {
			const std::string endpoint = endpoint_of(url);
			if (endpoint.rfind("/api/diary?", 0) == 0) return json_response(R"({"month":"2026-07","items":[]})");
			if (const auto tabula = empty_local_tabula(endpoint)) return *tabula;
			task_requests.push_back(endpoint);
			if (endpoint == "/api/tasks?limit=200&offset=0&kind=all") {
				std::string items;
				for (int i = 0; i < 200; ++i) items += (i ? "," : "") + std::string(R"({"id":)") + std::to_string(i) + R"(,"updated_at":1000})";
				return json_response(R"({"items":[)" + items + "]}");
			}
			return json_response(std::string(R"({"items":[{"id":")") + (repeat ? "5" : "a/b ü") + R"(","updated_at":"2026-07-04"}],"total":201})");
		};
	};
	MemoriaReader reader(BASE, fetch_with_pages(false), july_options("2026-07"));
	const auto batch = reader.list_documents(std::nullopt);
	GN_CHECK_EQ(batch.documents.size(), std::size_t{201});
	GN_CHECK(task_requests == (std::vector<std::string>{"/api/tasks?limit=200&offset=0&kind=all", "/api/tasks?limit=200&offset=200&kind=all"}));
	const auto& last = batch.documents.back();
	GN_CHECK_EQ(last.locator, std::string("tasks/a%2Fb%20%C3%BC"));
	GN_CHECK_EQ(last.native_id.value(), std::string("cache:tasks/a%2Fb%20%C3%BC"));
	GN_CHECK_EQ(last.mtime_ms, 1783123200000.0);	//日付だけは UTC の 0 時

	task_requests.clear();
	MemoriaReader repeating(BASE, fetch_with_pages(true), july_options("2026-07"));
	GN_CHECK_THROWS_WITH(repeating.list_documents(std::nullopt), SourceReaderError, "Memoria tasks pagination repeated id 5");
}

GN_TEST("skips notes with one warning when Memoria's Tabula is in shared mode") {
	std::vector<std::string> requested;
	std::vector<std::string> warnings;
	MemoriaReaderOptions options = july_options("2026-07");
	options.warning_sink = [&](const std::string& message) { warnings.push_back(message); };
	MemoriaReader reader(BASE, [&](const std::string& url, const portus::FetchRequest&) {
		const std::string endpoint = endpoint_of(url);
		requested.push_back(endpoint);
		if (endpoint.rfind("/api/diary?", 0) == 0) return json_response(R"({"month":"2026-07","items":[]})");
		if (endpoint == "/api/tabula") return json_response(R"({"url":"https://tabula.invalid/","mode":"shared"})");
		if (endpoint.rfind("/api/tasks?", 0) == 0) return json_response(R"({"items":[]})");
		return json_response(R"({"error":"unexpected endpoint"})", 404);
	}, options);
	GN_CHECK(reader.list_documents(std::nullopt).documents.empty());
	for (const auto& endpoint : requested) GN_CHECK(endpoint.rfind("/api/tabula/pages", 0) != 0);
	GN_CHECK_EQ(warnings.size(), std::size_t{1});
	GN_CHECK(warnings[0].find("notes are skipped") != std::string::npos);
	GN_CHECK(warnings[0].find("\"shared\" mode") != std::string::npos);
}

GN_TEST("pages Tabula notes by nextOffset and rejects malformed Tabula responses") {
	auto make = [](std::string tabula, std::optional<std::string> page_override) {
		return MemoriaReader(BASE, [tabula, page_override](const std::string& url, const portus::FetchRequest&) {
			const std::string endpoint = endpoint_of(url);
			if (endpoint.rfind("/api/diary?", 0) == 0) return json_response(R"({"month":"2026-07","items":[]})");
			if (endpoint == "/api/tabula") return json_response(tabula);
			if (page_override && endpoint.rfind("/api/tabula/pages?", 0) == 0) return json_response(*page_override);
			if (endpoint == "/api/tabula/pages?offset=0") return json_response(R"({"items":[{"id":"a","updatedAt":"2026-07-01T00:00:00.000Z"}],"nextOffset":1})");
			if (endpoint == "/api/tabula/pages?offset=1") return json_response(R"({"items":[{"id":"b","updatedAt":"2026-07-02T00:00:00.000Z"}],"nextOffset":null})");
			if (endpoint.rfind("/api/tasks?", 0) == 0) return json_response(R"({"items":[]})");
			return json_response(R"({"error":"unexpected endpoint"})", 404);
		}, july_options("2026-07"));
	};
	auto reader = make(R"({"mode":"local"})", std::nullopt);
	const auto batch = reader.list_documents(std::nullopt);
	GN_CHECK(locators_of(batch) == (std::vector<std::string>{"notes/a", "notes/b"}));
	GN_CHECK_EQ(batch.documents.at(0).native_id.value(), std::string("/api/tabula/pages/a"));
	GN_CHECK_THROWS_WITH(make("{}", std::nullopt).list_documents(std::nullopt), SourceReaderError, "tabula response must contain a mode");
	GN_CHECK_THROWS_WITH(make(R"({"mode":"local"})", R"({"items":[],"nextOffset":0})").list_documents(std::nullopt), SourceReaderError, "invalid nextOffset");
	GN_CHECK_THROWS_WITH(make(R"({"mode":"local"})", R"({"items":[{"id":"../x","updatedAt":"2026-07-01"}],"nextOffset":null})").list_documents(std::nullopt),
		SourceReaderError, "invalid id");
}

GN_TEST("refuses the retired /api/notes detail endpoint on retry") {
	MemoriaReader reader(BASE, [](const std::string&, const portus::FetchRequest&) { return json_response("{}"); });
	gn::readers::SourceDocumentDescriptor descriptor;
	descriptor.source = "memoria";
	descriptor.tier = 1;
	descriptor.locator = "notes/old";
	descriptor.mtime_ms = 1;
	descriptor.native_id = "/api/notes/old";
	GN_CHECK_THROWS_WITH(reader.read_document(descriptor), SourceReaderError, "invalid Memoria endpoint");
}

GN_TEST("reads tasks only through the reader instance that listed them") {
	auto fetch = [](const std::string& url, const portus::FetchRequest&) {
		const std::string endpoint = endpoint_of(url);
		if (endpoint.rfind("/api/diary?", 0) == 0) return json_response(R"({"month":"2026-07","items":[]})");
		if (endpoint.rfind("/api/tasks?", 0) == 0) return json_response(R"({"items":[{"id":7,"summary":"  Task  ","updated_at":2}]})");
		if (const auto tabula = empty_local_tabula(endpoint)) return *tabula;
		return json_response(R"({"items":[]})");
	};
	MemoriaReader listing(BASE, fetch, july_options("2026-07"));
	const auto batch = listing.list_documents(std::nullopt);
	const auto document = listing.read_document(batch.documents.at(0));
	GN_CHECK_EQ(document.title.value(), std::string("Task"));
	GN_CHECK_EQ(content_of(document), std::string("{\n  \"id\": 7,\n  \"summary\": \"  Task  \",\n  \"updated_at\": 2\n}"));
	GN_CHECK_EQ(gn::json::stringify(document.metadata), std::string(R"({"resource":"tasks"})"));

	MemoriaReader other(BASE, fetch, july_options("2026-07"));
	GN_CHECK_THROWS_WITH(other.read_document(batch.documents.at(0)), SourceReaderError, "reader instance that listed it");

	auto forged = batch.documents.at(0);
	forged.native_id = "/api/tasks/7?x=1";
	GN_CHECK_THROWS_WITH(listing.read_document(forged), SourceReaderError, "invalid Memoria endpoint");
}

GN_TEST("validates options and month boundaries") {
	MemoriaReaderOptions bad_month;
	bad_month.diary_history_start_month = "2026-13";
	GN_CHECK_THROWS_WITH(MemoriaReader(BASE, {}, bad_month), std::invalid_argument, "Memoria diaryHistoryStartMonth must use YYYY-MM");
	MemoriaReaderOptions bad_timeout;
	bad_timeout.timeout_ms = 0;
	GN_CHECK_THROWS_WITH(MemoriaReader(BASE, {}, bad_timeout), std::invalid_argument, "Memoria timeoutMs must be a positive integer");

	MemoriaReader future(BASE, [](const std::string&, const portus::FetchRequest&) { return json_response("{}"); }, july_options("2026-08"));
	GN_CHECK_THROWS_WITH(future.list_documents(std::nullopt), SourceReaderError,
		"Memoria diary history start 2026-08 is after current month 2026-07");

	MemoriaReader no_timestamp(BASE, [](const std::string& url, const portus::FetchRequest&) {
		if (endpoint_of(url).rfind("/api/diary?", 0) == 0) return json_response(R"({"month":"2026-07","items":[]})");
		if (const auto tabula = empty_local_tabula(endpoint_of(url))) return *tabula;
		return json_response(R"({"items":[{"id":"x","updated_at":null,"created_at":"yesterday"}]})");
	}, july_options("2026-07"));
	GN_CHECK_THROWS_WITH(no_timestamp.list_documents(std::nullopt), SourceReaderError, "Memoria resource has no valid update timestamp");
}

GN_TEST_MAIN()
