// Domain: elegantia-route
//test/elegantia/elegantia-client.test.ts の移植
#include <string>
#include <vector>

#include "check.hpp"
#include "config/errors.hpp"
#include "elegantia/elegantia_client.hpp"
#include "json/parse.hpp"

using namespace gn::elegantia;

namespace {

const ElegantiaAntipatternInput INPUT{
	.source_ref = "genius:card:01CARD",
	.title = "t",
	.summary = "s",
	.detect = { "d" },
	.fix = "f",
	.tags = {},
};

struct Call {
	std::string url;
	portus::FetchRequest request;
};

ElegantiaClient client(std::vector<Call>& calls, int status, std::string body) {
	return ElegantiaClient({
		.base_url = "http://127.0.0.1:17999",
		.timeout_ms = 1'000,
		.fetch = [&calls, status, body](const std::string& url, const portus::FetchRequest& request) {
			calls.push_back({ url, request });
			portus::FetchResponse response;
			response.status = status;
			response.body = body;
			return response;
		},
	});
}

}

GN_TEST("posts the payload and accepts both created (201) and existing (200)") {
	std::vector<Call> calls;
	GN_CHECK(client(calls, 201, R"({"id":"AP-G-1","created":true})").register_antipattern(INPUT) == (ElegantiaRegistration{ .id = "AP-G-1", .created = true }));
	GN_CHECK_EQ(calls.size(), std::size_t{ 1 });
	GN_CHECK_EQ(calls[0].url, std::string("http://127.0.0.1:17999/api/antipatterns"));
	GN_CHECK_EQ(calls[0].request.method, std::string("POST"));
	GN_CHECK_EQ(calls[0].request.timeout_ms, 1'000);
	GN_CHECK(gn::json::parse(calls[0].request.body) == antipattern_payload_json(INPUT));
	GN_CHECK_EQ(calls[0].request.body,
		std::string(R"({"sourceRef":"genius:card:01CARD","title":"t","summary":"s","detect":["d"],"fix":"f","tags":[],"augur":null})"));

	std::vector<Call> existing;
	GN_CHECK(client(existing, 200, R"({"id":"AP-G-1","created":false})").register_antipattern(INPUT) == (ElegantiaRegistration{ .id = "AP-G-1", .created = false }));
}

GN_TEST("throws on non-2xx, malformed bodies and unreachable hosts") {
	std::vector<Call> calls;
	try {
		(void)client(calls, 400, "secret body").register_antipattern(INPUT);
		GN_CHECK(false);
	} catch (const ElegantiaRequestError& error) {
		GN_CHECK_EQ(std::string(error.what()), std::string("Elegantia /api/antipatterns answered HTTP 400"));
	}
	GN_CHECK_THROWS_WITH(client(calls, 201, R"({"ok":true})").register_antipattern(INPUT), ElegantiaRequestError, "unexpected");
	GN_CHECK_THROWS_WITH(client(calls, 201, R"({"id":"","created":true})").register_antipattern(INPUT), ElegantiaRequestError, "unexpected");
	GN_CHECK_THROWS_WITH(client(calls, 201, "not json").register_antipattern(INPUT), ElegantiaRequestError, "invalid JSON");
	GN_CHECK_THROWS_WITH(client(calls, 204, "").register_antipattern(INPUT), ElegantiaRequestError, "HTTP 204");

	ElegantiaClient down({
		.base_url = "http://127.0.0.1:17999",
		.timeout_ms = 1'000,
		.fetch = [](const std::string&, const portus::FetchRequest&) -> portus::FetchResponse { throw portus::FetchError("fetch failed"); },
	});
	GN_CHECK_THROWS_WITH(down.register_antipattern(INPUT), ElegantiaRequestError, "unreachable");
}

GN_TEST("refuses non-loopback targets and a timeout that is not a positive integer") {
	GN_CHECK_THROWS_WITH(ElegantiaClient({ .base_url = "http://example.com:17999", .timeout_ms = 1, .fetch = {} }), gn::config::ConfigError, "loopback");
	GN_CHECK_THROWS_WITH(ElegantiaClient({ .base_url = "http://127.0.0.1:17999", .timeout_ms = 0, .fetch = {} }), std::invalid_argument, "timeoutMs");
}

GN_TEST_MAIN()
