// Domain: http-api
//HTTP の入口の境界 (test/api/security-limits.test.ts・ui-static.test.ts の「browser write protections」の移植) と、
//Node 版に無い経路 (行動ログからの案)。Node 版にある経路の応答は node_compat_test が比べる
#include <stdexcept>

#include "api/app.hpp"
#include "api/fake_services.hpp"
#include "check.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"

using namespace gn;
using json::Value;

namespace {

constexpr const char* CARD_BODY =
	R"({"domain":"work","visibility":"public","situation":"s","judgment":"j","rationale":"r","tags":[],"confidence":0.5})";

struct Sent {
	std::string method = "GET";
	std::string path;
	std::optional<std::string> body{};
	std::optional<std::string> content_type{};
	std::optional<std::string> origin{};
};

struct Harness {
	test::FakeApi fake;
	std::vector<std::string> warnings;
	api::ApiApp app;

	explicit Harness(std::vector<std::string> allowed_origins = {})
		: app(fake.services(), { .allowed_origins = std::move(allowed_origins),
			.warning_sink = [this](const std::string& message) { warnings.push_back(message); } }) {}

	api::ApiResponse send(Sent sent) {
		const std::size_t question = sent.path.find('?');
		api::ApiRequest request;
		request.method = std::move(sent.method);
		request.path = sent.path.substr(0, question);
		if (question != std::string::npos) request.query = api::parse_query(std::string_view(sent.path).substr(question + 1));
		request.origin = std::move(sent.origin);
		request.content_type = std::move(sent.content_type);
		request.body = sent.body.value_or("");
		return app.handle(std::move(request));
	}
	api::ApiResponse get(const std::string& path, std::optional<std::string> origin = {}) {
		return send({ .path = path, .origin = std::move(origin) });
	}
	api::ApiResponse json(const std::string& method, const std::string& path, const std::string& body) {
		return send({ .method = method, .path = path, .body = body, .content_type = "application/json" });
	}
	std::string last_call() const { return fake.calls.empty() ? "" : json::stringify(fake.calls.back()); }
};

std::string error_of(const api::ApiResponse& response) { return json::parse(response.body).find("error")->as_string(); }

}

GN_TEST("rejects request bodies before JSON parsing when they exceed the global limit") {
	Harness harness;
	const auto response = harness.json("POST", "/api/clone/query", R"({"text":")" + std::string(api::MAX_API_BODY_BYTES, 'x') + "\"}");
	GN_CHECK_EQ(response.status, 413);
	GN_CHECK_EQ(response.body, std::string(R"({"error":"Request body is too large"})"));
	GN_CHECK(harness.fake.calls.empty());
}

GN_TEST("returns 400 for an oversized card field within the HTTP body limit") {
	Harness harness;
	const std::string body = R"({"domain":"work","visibility":"public","situation":"s","judgment":")"
		+ std::string(domain::MAX_CARD_TEXT_LENGTH + 1, 'x') + R"(","rationale":"r","confidence":0.5})";
	GN_CHECK_EQ(harness.json("POST", "/api/clone/cards", body).status, 400);
	GN_CHECK(harness.fake.calls.empty());
}

GN_TEST("returns 400 for oversized feedback and for a false public-only marker") {
	Harness harness;
	const std::string path = "/api/clone/cards/card-1/feedback";
	GN_CHECK_EQ(harness.json("POST", path, R"({"rating":"good","note":")" + std::string(domain::MAX_FEEDBACK_NOTE_LENGTH + 1, 'x') + "\"}").status, 400);
	GN_CHECK_EQ(harness.json("POST", path, R"({"rating":"good","publicOnly":false})").status, 400);
	GN_CHECK(harness.fake.calls.empty());
}

GN_TEST("requires application/json on mutating requests") {
	Harness harness;
	const auto missing = harness.send({ .method = "POST", .path = "/api/clone/cards", .body = CARD_BODY });
	GN_CHECK_EQ(missing.status, 415);
	GN_CHECK_EQ(error_of(missing), std::string("Content-Type: application/json is required"));
	for (const char* type : { "application/x-www-form-urlencoded", "multipart/form-data; boundary=x", "text/plain" }) {
		GN_CHECK_EQ(harness.send({ .method = "POST", .path = "/api/clone/cards", .body = CARD_BODY, .content_type = type }).status, 415);
		GN_CHECK_EQ(harness.send({ .method = "PATCH", .path = "/api/clone/cards/01CARD", .body = CARD_BODY, .content_type = type }).status, 415);
	}
	GN_CHECK(harness.fake.calls.empty());
	//引数の付いた JSON の型は通り、空の PATCH は 415 ではなく入力の誤りとして断る
	GN_CHECK_EQ(harness.send({ .method = "PATCH", .path = "/api/clone/cards/01CARD", .body = "{}",
		.content_type = "application/json; charset=utf-8" }).status, 400);
}

GN_TEST("keeps reads working without a content type") {
	Harness harness;
	GN_CHECK_EQ(harness.get("/api/clone/cards").status, 200);
}

GN_TEST("rejects requests carrying a non-loopback Origin") {
	Harness harness;
	const auto read = harness.get("/api/clone/cards", "https://evil.example");
	GN_CHECK_EQ(read.status, 403);
	GN_CHECK_EQ(error_of(read), std::string("Cross-origin requests are not allowed"));
	GN_CHECK_EQ(harness.send({ .method = "POST", .path = "/api/clone/cards", .body = CARD_BODY, .content_type = "application/json",
		.origin = "https://evil.example" }).status, 403);
	GN_CHECK_EQ(harness.get("/api/clone/cards", "null").status, 403);
	GN_CHECK_EQ(harness.get("/api/clone/cards", "http://127.0.0.1.evil.example").status, 403);
	GN_CHECK_EQ(harness.get("/ui/", "https://evil.example").status, 403);
	GN_CHECK(harness.fake.calls.empty());
}

GN_TEST("accepts a declared origin and nothing that merely resembles it") {
	std::vector<std::string> allowed;
	allowed.emplace_back("https://genius.example.com");
	Harness harness(std::move(allowed));
	GN_CHECK_EQ(harness.get("/api/clone/cards", "https://genius.example.com").status, 200);
	GN_CHECK_EQ(harness.send({ .method = "POST", .path = "/api/clone/cards", .body = CARD_BODY, .content_type = "application/json",
		.origin = "https://genius.example.com" }).status, 201);
	for (const char* origin : { "http://genius.example.com", "https://genius.example.com.evil.example", "https://evil.example" }) {
		GN_CHECK_EQ(harness.get("/api/clone/cards", origin).status, 403);
	}
}

GN_TEST("accepts loopback origins so the served UI can call the API") {
	Harness harness;
	for (const char* origin : { "http://127.0.0.1:4230", "http://localhost:4230" }) GN_CHECK_EQ(harness.get("/api/clone/cards", origin).status, 200);
}

GN_TEST("never emits CORS headers, and offers no preflight") {
	Harness harness;
	const auto preflight = harness.send({ .method = "OPTIONS", .path = "/api/clone/cards", .origin = "https://evil.example" });
	GN_CHECK_EQ(preflight.status, 403);
	std::vector<api::ApiResponse> responses;
	responses.push_back(preflight);
	responses.push_back(harness.get("/healthz"));
	responses.push_back(harness.get("/api/clone/cards", "http://127.0.0.1:4230"));
	for (const auto& response : responses) {
		for (const auto& [name, value] : response.headers) GN_CHECK(!name.starts_with("access-control-"));
	}
}

GN_TEST("走っている run と重なる取り込みは 409、設定の無いソースは 400 で断る") {
	Harness harness;
	const auto busy = harness.json("POST", "/api/clone/ingest/run", R"({"sources":["claude-jsonl"],"tier2":true,"budgetFiles":98})");
	GN_CHECK_EQ(busy.status, 409);
	GN_CHECK_EQ(error_of(busy), std::string("Ingest source already has an active run: claude-jsonl"));
	GN_CHECK_EQ(harness.json("POST", "/api/clone/ingest/run", R"({"sources":["claude-jsonl"],"tier2":true,"budgetFiles":99})").status, 400);
}

GN_TEST("書き出しは知らない項目を断る") {
	Harness harness;
	GN_CHECK_EQ(harness.get("/api/clone/export?visibility=public").status, 200);
	GN_CHECK_EQ(harness.get("/api/clone/export?visibility=public&catgory=general").status, 400);
}

GN_TEST("想定外の例外の中身は応答に出さず、警告の口にだけ出す") {
	Harness harness;
	const auto response = harness.get("/api/clone/cards/broken");
	GN_CHECK_EQ(response.status, 500);
	GN_CHECK_EQ(response.body, std::string(R"({"error":"Internal server error"})"));
	GN_CHECK_EQ(harness.warnings.size(), std::size_t{ 1 });
	GN_CHECK_EQ(harness.warnings.at(0), std::string("[api-error] database is locked: secret detail"));
}

GN_TEST("/ui/ は移さないので 404") {
	Harness harness;
	GN_CHECK_EQ(harness.get("/ui/").status, 404);
	GN_CHECK_EQ(harness.get("/ui").status, 404);
}

GN_TEST("@verifies SPEC-GENIUS-OUTCOME-LIFELOG 案の一覧は外へ出してよいまとめと、id だけの根拠を返す") {
	Harness harness;
	const auto response = harness.get("/api/clone/outcome-proposals?status=proposed&limit=5&offset=1");
	GN_CHECK_EQ(response.status, 200);
	GN_CHECK_EQ(harness.last_call(), std::string(R"({"op":"outcomeProposals.list","input":{"status":"proposed","limit":5,"offset":1}})"));
	GN_CHECK_EQ(response.body, std::string(R"({"proposals":[{"cardId":"plain","verdict":"match","confidence":0.8,"adoptedDecision":"採用した",)"
		R"("actualResult":"結果","evidenceSummary":[{"kind":"git_commit","count":2,"firstDate":"2026-12-02","lastDate":"2026-12-05"},)"
		R"({"kind":"work_time","count":1,"firstDate":"2026-12-03","lastDate":"2026-12-03"}],)"
		R"("evidence":[{"kind":"git_commit","date":"2026-12-02","memoriaId":"42"},{"kind":"git_commit","date":"2026-12-05","memoriaId":"43"},)"
		R"({"kind":"work_time","date":"2026-12-03","memoriaId":null}],"skippedKinds":["sleep"],"model":"local","status":"proposed",)"
		R"("decidedVerdict":null,"decidedBy":null,"decidedAt":null,"createdAt":9}]})"));
	GN_CHECK_EQ(harness.get("/api/clone/outcome-proposals").status, 200);
	GN_CHECK_EQ(harness.last_call(), std::string(R"({"op":"outcomeProposals.list","input":{"status":null,"limit":50,"offset":0}})"));
	GN_CHECK_EQ(harness.get("/api/clone/outcome-proposals?status=unknown").status, 400);
	GN_CHECK_EQ(harness.get("/api/clone/outcome-proposals?limit=501").status, 400);
	GN_CHECK_EQ(harness.get("/api/clone/stats/outcome-proposals").body,
		std::string(R"({"proposed":1,"confirmed":2,"corrected":3,"rejected":4,"unknown":5})"));
}

GN_TEST("@verifies SPEC-GENIUS-OUTCOME-LIFELOG 案の確定は操作ごとに決まった項目だけを受け、語彙の外の via を丸めない") {
	Harness harness;
	const std::string path = "/api/clone/outcome-proposals/plain/decision";
	const auto confirmed = harness.json("POST", path, R"({"action":"confirm","by":" km ","via":"discord"})");
	GN_CHECK_EQ(confirmed.status, 200);
	GN_CHECK_EQ(harness.last_call(),
		std::string(R"({"op":"outcomeProposals.decide","input":{"cardId":"plain","action":"confirm","by":"km","via":"discord"}})"));
	const Value body = json::parse(confirmed.body);
	GN_CHECK_EQ(body.find("proposal")->find("status")->as_string(), std::string("confirmed"));
	GN_CHECK_EQ(body.find("outcome")->find("verdict")->as_string(), std::string("match"));

	GN_CHECK_EQ(harness.json("POST", path, R"({"action":"correct","by":"km","via":"cli","verdict":"mismatch","adoptedDecision":"a","actualResult":"b"})").status, 200);
	GN_CHECK_EQ(harness.last_call(), std::string(R"({"op":"outcomeProposals.decide","input":{"cardId":"plain","action":"correct","by":"km","via":"cli",)"
		R"("verdict":"mismatch","adoptedDecision":"a","actualResult":"b"}})"));

	const auto rejected = harness.json("POST", path, R"({"action":"reject","by":"km","via":"api"})");
	GN_CHECK(json::parse(rejected.body).find("outcome")->is_null());

	harness.fake.calls.clear();
	const auto unknown_via = harness.json("POST", path, R"({"action":"confirm","by":"km","via":"slack"})");
	GN_CHECK_EQ(unknown_via.status, 400);
	GN_CHECK_EQ(error_of(unknown_via), std::string(R"(Invalid option: expected one of "api"|"ui"|"cli"|"discord")"));
	GN_CHECK_EQ(harness.json("POST", path, R"({"action":"confirm","by":"km"})").status, 400);
	GN_CHECK_EQ(harness.json("POST", path, R"({"action":"correct","by":"km","via":"cli"})").status, 400);
	GN_CHECK_EQ(harness.json("POST", path, R"({"action":"confirm","by":"km","via":"cli","verdict":"match"})").status, 400);
	GN_CHECK(harness.fake.calls.empty());

	const std::string decision = R"({"action":"reject","by":"km","via":"api"})";
	const auto status_of = [&](const char* id) { return harness.json("POST", std::string("/api/clone/outcome-proposals/") + id + "/decision", decision).status; };
	GN_CHECK_EQ(status_of("missing"), 404);
	GN_CHECK_EQ(status_of("discarded"), 409);
	GN_CHECK_EQ(status_of("conflict"), 409);
	GN_CHECK_EQ(status_of("broken"), 500);
}

GN_TEST_MAIN()
