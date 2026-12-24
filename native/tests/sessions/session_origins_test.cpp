// Domain: session-discard
//Concordia のセッションの終わりの状態と、カードの元のセッション (test/ingest/ended-session-discard.test.ts の
//ConcordiaSessionStatusClient の部分と、TranscriptSessionOrigins)
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "config/errors.hpp"
#include "sessions/concordia_session_status_client.hpp"
#include "sessions/transcript_session_origins.hpp"

using namespace gn::sessions;

namespace {

const std::string SESSION_ID = "lictor-11111111-2222-3333-4444-555555555555";

struct Calls {
	std::vector<std::string> urls;
	std::vector<int> timeouts;
};

ConcordiaSessionStatusClient client(Calls& calls, int status, std::string body, std::string base_url = "http://127.0.0.1:11111") {
	return ConcordiaSessionStatusClient({
		.base_url = std::move(base_url),
		.fetch = [&calls, status, body](const std::string& url, const portus::FetchRequest& request) {
			calls.urls.push_back(url);
			calls.timeouts.push_back(request.timeout_ms);
			portus::FetchResponse response;
			response.status = status;
			response.body = body;
			return response;
		},
		.timeout_ms = std::nullopt,
	});
}

}

GN_TEST("maps terminal statuses to ended and the rest to live") {
	for (const std::string status : { "ended", "lost", "abandoned" }) {
		Calls calls;
		GN_CHECK(client(calls, 200, R"({"session":{"status":")" + status + R"("}})").lookup(SESSION_ID) == SessionEndState::ended(status));
	}
	Calls calls;
	GN_CHECK(client(calls, 200, R"({"session":{"status":"active"}})").lookup(SESSION_ID) == SessionEndState::live("active"));
	GN_CHECK(client(calls, 200, R"({"session":{"status":"blocked"}})").lookup(SESSION_ID) == SessionEndState::live("blocked"));
}

GN_TEST("asks GET /v1/sessions/:id on the configured origin with the default timeout") {
	Calls calls;
	(void)client(calls, 200, R"({"session":{"status":"active"}})", "http://localhost:4300/prefix/").lookup(SESSION_ID);
	GN_CHECK(calls.urls == std::vector<std::string>{ "http://localhost:4300/v1/sessions/" + SESSION_ID });
	GN_CHECK(calls.timeouts == std::vector<int>{ 5000 });
}

GN_TEST("treats unreachable, unknown sessions, and odd answers as unknown") {
	ConcordiaSessionStatusClient unreachable({
		.base_url = "http://127.0.0.1:11111",
		.fetch = [](const std::string&, const portus::FetchRequest&) -> portus::FetchResponse { throw portus::FetchError("ECONNREFUSED"); },
		.timeout_ms = std::nullopt,
	});
	GN_CHECK(unreachable.lookup(SESSION_ID) == SessionEndState::unknown("Concordia unreachable: ECONNREFUSED"));
	Calls calls;
	GN_CHECK(client(calls, 404, R"({"error":"not_found"})").lookup(SESSION_ID) == SessionEndState::unknown("Concordia does not know the session (404)"));
	GN_CHECK(client(calls, 500, "{}").lookup(SESSION_ID) == SessionEndState::unknown("Concordia answered HTTP 500"));
	GN_CHECK(client(calls, 200, R"({"session":{}})").lookup(SESSION_ID) == SessionEndState::unknown("Concordia session response has no status"));
	GN_CHECK(client(calls, 200, "not json").lookup(SESSION_ID) == SessionEndState::unknown("Concordia returned a non-JSON session response"));
	GN_CHECK(client(calls, 200, R"({"session":{"status":"paused"}})").lookup(SESSION_ID)
		== SessionEndState::unknown("Concordia reported an unrecognised status: paused"));
	const std::size_t before = calls.urls.size();
	GN_CHECK(client(calls, 200, R"({"session":{"status":"ended"}})").lookup("../etc") == SessionEndState::unknown("session id has an unexpected shape"));
	GN_CHECK_EQ(calls.urls.size(), before);
}

GN_TEST("refuses a non-loopback Concordia base URL") {
	GN_CHECK_THROWS(ConcordiaSessionStatusClient({ .base_url = "http://example.com", .fetch = {}, .timeout_ms = std::nullopt }));
	GN_CHECK_THROWS_WITH(ConcordiaSessionStatusClient({ .base_url = "http://127.0.0.1:1", .fetch = {}, .timeout_ms = 0 }),
		std::invalid_argument, "timeoutMs must be a positive integer");
}

GN_TEST("resolves a card source ref to the session of its transcript only for transcript readers") {
	std::vector<std::string> asked;
	TranscriptSessionOrigins origins({ { "claude-jsonl", [&](const std::string& locator) -> std::optional<std::string> {
		asked.push_back(locator);
		return locator == "project/session.jsonl" ? std::optional<std::string>(SESSION_ID) : std::nullopt;
	} } });
	GN_CHECK(origins.session_id_for_source_ref("claude-jsonl:project/session.jsonl#card-sha256-abc") == std::optional<std::string>(SESSION_ID));
	GN_CHECK(origins.session_id_for_source_ref("claude-jsonl:project/other.jsonl") == std::nullopt);
	GN_CHECK(origins.session_id_for_source_ref("memory:notes.md#card-sha256-abc") == std::nullopt);
	GN_CHECK(origins.session_id_for_source_ref("interview:Q1#A1") == std::nullopt);
	GN_CHECK(origins.session_id_for_source_ref("claude-jsonl:#card") == std::nullopt);
	GN_CHECK(origins.session_id_for_source_ref(":x") == std::nullopt);
	GN_CHECK(origins.session_id_for_source_ref("no-separator") == std::nullopt);
	GN_CHECK(asked == (std::vector<std::string>{ "project/session.jsonl", "project/other.jsonl" }));
}

GN_TEST_MAIN()
