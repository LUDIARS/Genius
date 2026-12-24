// Domain: http-api
//test/client-http.test.ts の移植 (W5b)。ケース名は TS の it('…') と同じ
#include <string>
#include <vector>

#include "check.hpp"
#include "client/base_url.hpp"
#include "client/contracts.hpp"
#include "client/genius_http_client.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "temp_dir.hpp"

using namespace gn;
using client::GeniusHttpClient;
using json::Value;

namespace {

const std::string INGEST_RUN = R"({"id":"01J00000000000000000000001","sources":["memory"],"status":"completed-with-errors","filesProcessed":3,"cardsCreated":2,)"
	R"("cardsMerged":0,"skipped":1,"failedDocuments":1,"elegantia":{"registered":1,"failed":0},"startedAt":1,"finishedAt":2,"error":null,"unresolvedFailures":1})";
const std::string CARD = R"({"id":"01J00000000000000000000000","domain":"work","visibility":"public","category":null,"situation":"A decision is needed",)"
	R"("judgment":"Choose the reversible option","rationale":"It preserves information","tags":["design"],"sourceRef":"memory:fixture#decision",)"
	R"("sourceTier":1,"confidence":0.9,"supersededBy":null,"retiredAt":null,"createdAt":1,"updatedAt":1,"score":0.87})";

struct Call {
	std::string url;
	portus::FetchRequest request;
};

struct FakeServer {
	std::string body;
	int status = 200;
	std::vector<Call> calls{};

	GeniusHttpClient client(const std::string& base_url = "http://127.0.0.1:4230") {
		return GeniusHttpClient({ .base_url = base_url, .fetch = [this](const std::string& url, const portus::FetchRequest& request) {
			calls.push_back({ .url = url, .request = request });
			portus::FetchResponse response;
			response.status = status;
			response.body = body;
			return response;
		} });
	}
};

std::string replaced(std::string text, const std::string& from, const std::string& to) {
	const std::size_t at = text.find(from);
	if (at == std::string::npos) throw test::Failure("fixture does not contain " + from);
	return text.replace(at, from.size(), to);
}

}

GN_TEST("queries the local API without following redirects") {
	FakeServer server{ .body = R"({"cards":[)" + CARD + R"(],"tookMs":12})" };
	const Value result = server.client("http://127.0.0.1:4230/").query(json::parse(R"({"text":" reversible ","domain":"work","k":8})"));
	GN_CHECK_EQ(json::stringify(result), server.body);
	GN_CHECK_EQ(server.calls.size(), std::size_t{ 1 });
	GN_CHECK_EQ(server.calls[0].url, std::string("http://127.0.0.1:4230/api/clone/query"));
	GN_CHECK(!server.calls[0].request.return_redirects);	//portus::fetch は 3xx を FetchError にする (redirect: "error")
	GN_CHECK_EQ(server.calls[0].request.body, std::string(R"({"text":"reversible","domain":"work","k":8})"));
}

GN_TEST("rejects non-loopback and non-http base URLs") {
	GN_CHECK_THROWS_WITH(client::normalize_loopback_base_url("https://127.0.0.1:4230"), client::BaseUrlError, "must use http");
	GN_CHECK_THROWS_WITH(client::normalize_loopback_base_url("http://example.com:4230"), client::BaseUrlError, "loopback");
}

GN_TEST("surfaces status without copying a non-success response body") {
	FakeServer server{ .body = "database unavailable", .status = 503 };
	try {
		(void)server.client("http://localhost:4230").query(json::parse(R"({"text":"query"})"));
		throw test::Failure("expected GeniusHttpClientError");
	} catch (const client::GeniusHttpClientError& error) {
		GN_CHECK(error.status == 503);
		GN_CHECK_EQ(std::string(error.what()), std::string("Genius query failed with HTTP 503"));
	}
}

GN_TEST("batches several queries through /api/clone/query-batch in one request") {
	FakeServer server{ .body = R"({"results":[{"cards":[)" + CARD + R"(],"tookMs":3},{"cards":[],"tookMs":4}]})" };
	std::vector<Value> inputs;
	inputs.push_back(json::parse(R"({"text":"reversible","k":8})"));
	inputs.push_back(json::parse(R"({"text":"irreversible","k":8})"));
	const std::vector<Value> results = server.client().query_many(inputs);
	GN_CHECK_EQ(results.size(), std::size_t{ 2 });
	GN_CHECK_EQ(json::stringify(results[1]), std::string(R"({"cards":[],"tookMs":4})"));
	GN_CHECK_EQ(server.calls.size(), std::size_t{ 1 });
	GN_CHECK_EQ(server.calls[0].url, std::string("http://127.0.0.1:4230/api/clone/query-batch"));
	GN_CHECK_EQ(server.calls[0].request.body, std::string(R"({"queries":[{"text":"reversible","k":8},{"text":"irreversible","k":8}]})"));
	GN_CHECK(server.client().query_many({}).empty());
	GN_CHECK_EQ(server.calls.size(), std::size_t{ 1 });
}

GN_TEST("rejects a batch response whose result count does not match the request") {
	FakeServer server{ .body = R"({"results":[{"cards":[],"tookMs":1}]})" };
	std::vector<Value> inputs;
	inputs.push_back(json::parse(R"({"text":"a"})"));
	inputs.push_back(json::parse(R"({"text":"b"})"));
	GN_CHECK_THROWS_WITH(server.client().query_many(inputs), client::GeniusHttpClientError, "returned 1 results for 2 inputs");
}

GN_TEST("reads an ingest run status including completed-with-errors") {
	FakeServer server{ .body = INGEST_RUN };
	GN_CHECK_EQ(json::stringify(server.client().get_ingest_run("01J00000000000000000000001")), INGEST_RUN);
	GN_CHECK_EQ(server.calls[0].url, std::string("http://127.0.0.1:4230/api/clone/ingest/runs/01J00000000000000000000001"));
	GN_CHECK_EQ(server.calls[0].request.method, std::string("GET"));
}

GN_TEST("reads a run from a server without the Elegantia counters as null") {
	FakeServer server{ .body = replaced(INGEST_RUN, R"("elegantia":{"registered":1,"failed":0},)", "") };
	GN_CHECK(server.client().get_ingest_run("run-1").find("elegantia")->is_null());
}

GN_TEST("rejects an ingest run status that omits the failure counters") {
	FakeServer server{ .body = replaced(INGEST_RUN, R"("failedDocuments":1,)", "") };
	GN_CHECK_THROWS_WITH(server.client().get_ingest_run("run-1"), client::GeniusHttpClientError, "invalid response");
}

GN_TEST("rejects malformed success responses") {
	FakeServer server{ .body = R"({"cards":"wrong","tookMs":1})" };
	GN_CHECK_THROWS_WITH(server.client().query(json::parse(R"({"text":"query"})")), client::GeniusHttpClientError, "invalid response");
}

GN_TEST("sends validated feedback with an encoded card id and public-only restriction") {
	FakeServer server{ .body = R"({"id":"feedback-1","summary":{"great":0,"good":1,"poor":0,"notInCase":0},"archived":false})" };
	const Value result = server.client().send_card_feedback(json::parse(R"({"cardId":"card/one","rating":"good","note":" useful "})"), true);
	GN_CHECK_EQ(json::stringify(result), server.body);
	GN_CHECK_EQ(server.calls[0].url, std::string("http://127.0.0.1:4230/api/clone/cards/card%2Fone/feedback"));
	GN_CHECK_EQ(server.calls[0].request.body, std::string(R"({"cardId":"card/one","rating":"good","note":"useful","publicOnly":true})"));
}

GN_TEST("treats completed-with-errors as a finished, successful run") {
	GN_CHECK(!client::is_ingest_run_finished("running"));
	GN_CHECK(client::is_ingest_run_finished("completed-with-errors") && client::is_ingest_run_finished("failed"));
	GN_CHECK(client::is_ingest_run_successful("completed") && client::is_ingest_run_successful("completed-with-errors"));
	GN_CHECK(!client::is_ingest_run_successful("failed") && !client::is_ingest_run_successful("running"));
}

GN_TEST("uses an explicit loopback URL or the configured port") {
	GN_CHECK_EQ(client::resolve_genius_base_url(config::fixed_environment({ { "GENIUS_BASE_URL", "http://localhost:5000/" } })), std::string("http://localhost:5000"));
	GN_CHECK_EQ(client::resolve_genius_base_url(config::fixed_environment({ { "GENIUS_PORT", "5001" } })), std::string("http://127.0.0.1:5001"));
	GN_CHECK_EQ(client::resolve_genius_base_url(config::fixed_environment({}), 4321), std::string("http://127.0.0.1:4321"));
	GN_CHECK_THROWS_WITH(client::resolve_genius_base_url(config::fixed_environment({})), client::BaseUrlError, "config");
}

GN_TEST("fails on an invalid port rather than falling back") {
	GN_CHECK_THROWS_WITH(client::resolve_genius_base_url(config::fixed_environment({ { "GENIUS_PORT", "0" } })), client::BaseUrlError, "between 1 and 65535");
	GN_CHECK_THROWS_WITH(client::resolve_genius_base_url(config::fixed_environment({ { "GENIUS_PORT", "not-a-port" } })), client::BaseUrlError, "integer");
}

//--- C++ 版で足したケース ------------------------------------------------------------------------------

GN_TEST("サーバが足した decidedBy などのあるカードを読み、知らない key は捨てる") {
	const std::string current = replaced(replaced(CARD, R"("supersededBy":null,)", R"("decidedBy":"km","supersededBy":null,)"), R"("createdAt")",
		R"("discardedAt":5,"discardReason":"ended-session","createdAt")");
	FakeServer server{ .body = R"({"cards":[)" + replaced(current, R"("score")", R"("future":{"x":1},"score")") + R"(],"tookMs":1,"other":true})" };
	const Value result = server.client().query(json::parse(R"({"text":"x"})"));
	GN_CHECK_EQ(json::stringify(result), R"({"cards":[)" + current + R"(],"tookMs":1})");
	const Value shown = client::to_public_query_result(result);
	const Value& card = shown.find("cards")->as_array().at(0);
	for (const char* hidden : { "id", "sourceRef", "decidedBy", "discardReason" }) GN_CHECK(card.find(hidden) == nullptr);
}

GN_TEST("public でないカードは外へ渡す形にしない") {
	FakeServer server{ .body = R"({"cards":[)" + replaced(CARD, R"("public")", R"("sensitive")") + R"(],"tookMs":1})" };
	const Value result = server.client().query(json::parse(R"({"text":"x"})"));
	GN_CHECK_THROWS_WITH(client::to_public_query_result(result), std::logic_error, "non-public card");
}

GN_TEST("入力の誤りは要求を送らずに断る") {
	FakeServer server;
	const GeniusHttpClient http = server.client();
	GN_CHECK_THROWS_WITH(http.query(json::parse(R"({"text":" ","x":1})")), client::ClientInputError, "text: Too small");
	GN_CHECK_THROWS_WITH(http.query(json::parse(R"({"text":"a","k":0})")), client::ClientInputError, "k: Too small");
	GN_CHECK_THROWS_WITH(http.send_card_feedback(json::parse(R"({"cardId":"c","rating":"bad"})")), client::ClientInputError, "rating: Invalid option");
	GN_CHECK(server.calls.empty());
}

GN_TEST("通信の失敗は経路と理由を添える") {
	const GeniusHttpClient http({ .base_url = "http://127.0.0.1:4230", .fetch = [](const std::string&, const portus::FetchRequest&) -> portus::FetchResponse {
		throw portus::FetchError("connection refused");
	} });
	GN_CHECK_THROWS_WITH(http.query(json::parse(R"({"text":"a"})")), client::GeniusHttpClientError, "Genius request failed: /api/clone/query (connection refused)");
}

GN_TEST("GENIUS_BASE_URL があれば設定ファイルを読まない") {
	const test::TempDir empty;
	config::LoadConfigOptions options;
	options.cwd = empty.path().string();
	options.environment = config::fixed_environment({ { "GENIUS_BASE_URL", "http://localhost:5000" } });
	std::string called;
	const GeniusHttpClient http = client::create_genius_http_client(options, [&called](const std::string& url, const portus::FetchRequest&) {
		called = url;
		portus::FetchResponse response;
		response.status = 200;
		response.body = R"({"cards":[],"tookMs":0})";
		return response;
	});
	(void)http.query(json::parse(R"({"text":"a"})"));
	GN_CHECK_EQ(called, std::string("http://localhost:5000/api/clone/query"));
	options.environment = config::fixed_environment({});
	GN_CHECK_THROWS_WITH(client::create_genius_http_client(options), std::exception, "genius.config.example.json");
}

GN_TEST_MAIN()
