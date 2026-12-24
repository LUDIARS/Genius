// Domain: cli-and-eval
//genius の CLI を PostgreSQL の上で動かす: test/cli.test.ts の移植と、DB を直接使うコマンド・本物のサーバとの往復 (W5b)
//  要求の形と文面の細かい突き合わせは cli_node_compat_test.cpp
#include <map>
#include <string>
#include <vector>

#include "cards/pg_card_repository.hpp"
#include "check.hpp"
#include "commands/cli.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "outcome/fake_lifelog.hpp"
#include "pg_migrated_session.hpp"
#include "runtime/genius_runtime_fixture.hpp"
#include "runtime/http_transport.hpp"

using namespace gn;
using json::Value;

namespace {

//席と分類に決まったラベルを返す。label が空なら毎回失敗する
class LabelLlm final : public distill::DistillLlm {
public:
	explicit LabelLlm(std::string label) : label_(std::move(label)) {}
	void assert_ready() override {}
	std::string complete(const distill::DistillCompletionRequest&) override {
		if (label_.empty()) throw std::runtime_error("backend is down");
		return R"({"label":")" + label_ + R"("})";
	}

private:
	std::string label_;
};

struct Cli {
	test::TestSchema schema;
	test::Installation installation;
	std::map<std::string, std::string> environment;
	net::Fetch fetch;
	std::string label;
	clock::Clock clock;
	std::string output;

	//引数を {} でまとめて渡すと GCC 15 の TSan ビルドが free-nonheap-object を誤検知するので、1 つずつ入れる
	template <class... Arguments>
	int run(const Arguments&... arguments) {
		std::vector<std::string> argv;
		(argv.emplace_back(arguments), ...);
		output.clear();
		commands::CliDependencies dependencies;
		dependencies.config.config_path = installation.config_path;
		dependencies.config.environment = config::fixed_environment(environment);
		dependencies.fetch = fetch;
		dependencies.write_stdout = [this](const std::string& text) { output += text; };
		dependencies.make_pool = [this] { return schema.pool({ .capacity = 4 }); };
		dependencies.make_llm = [this] { return std::make_unique<LabelLlm>(label); };
		dependencies.clock = clock;
		return commands::run_cli(argv, std::move(dependencies));
	}
	//最後に出した JSON (進み具合の行の後ろ)
	Value printed() const {
		const std::size_t start = output.starts_with("{") ? 0 : output.find("\n{");
		if (start == std::string::npos) throw test::Failure("no JSON in: " + output);
		return json::parse(output.substr(start));
	}
	std::string insert_card(const std::string& visibility = "public", std::int64_t created_at = 1'000) {
		const auto pool = test::PgMigratedSession::migrated_pool(schema);
		pg::Session session(*pool);
		domain::CreateCardInput in;
		in.domain = "work";
		in.visibility = visibility;
		in.situation = "situation";
		in.judgment = "judgment";
		in.rationale = "rationale";
		in.confidence = 0.5;
		in.source_ref = "manual:fixture";
		in.source_tier = 1;
		return cards::PgCardRepository(session, { .id_factory = {}, .clock = [created_at] { return created_at; } }).create(in).id;
	}
};

struct Requests {
	std::vector<std::string> lines;

	net::Fetch fetch() {
		return [this](const std::string& url, const portus::FetchRequest& request) {
			lines.push_back(url.substr(url.find("/api")) + " " + request.body);
			if (url.ends_with("/query")) return test::response(200, R"({"cards":[],"tookMs":1})");
			if (url.ends_with("/ingest/run")) return test::response(202, R"({"id":"run-1","status":"running"})");
			if (url.ends_with("/stats")) return test::response(200, R"({"total":0})");
			return test::response(404, R"({"error":"unexpected request"})");
		};
	}
};

}

GN_TEST("routes query, ingest, and stats through the configured loopback API") {
	Cli cli;
	Requests requests;
	cli.fetch = requests.fetch();
	GN_CHECK_EQ(cli.run("query", "reversible choice", "--domain", "work"), 0);
	GN_CHECK_EQ(cli.run("ingest", "--sources", "memory", "--allow-missing"), 0);
	GN_CHECK(cli.output.contains("\"run-1\""));
	GN_CHECK_EQ(cli.run("stats"), 0);
	GN_CHECK_EQ(requests.lines.size(), std::size_t{ 3 });
	GN_CHECK_EQ(requests.lines[0], std::string(R"(/api/clone/query {"text":"reversible choice","domain":"work","k":8})"));
	GN_CHECK_EQ(requests.lines[1], std::string(R"(/api/clone/ingest/run {"sources":["memory"],"tier2":false,"allowMissing":true,"retryFailed":false})"));
	GN_CHECK_EQ(requests.lines[2], std::string("/api/clone/stats "));
}

GN_TEST("parses the exact args encoded by the ingest:tier2-nightly npm script (Memoria #550)") {
	Cli cli;
	Requests requests;
	cli.fetch = requests.fetch();
	GN_CHECK_EQ(cli.run("ingest", "--sources", "claude-jsonl,codex-jsonl", "--tier2"), 0);
	GN_CHECK_EQ(requests.lines.at(0),
		std::string(R"(/api/clone/ingest/run {"sources":["claude-jsonl","codex-jsonl"],"tier2":true,"allowMissing":false,"retryFailed":false})"));
}

GN_TEST("still forwards an explicit --budget-files as a Tier 2 cap") {
	Cli cli;
	Requests requests;
	cli.fetch = requests.fetch();
	GN_CHECK_EQ(cli.run("ingest", "--sources", "claude-jsonl,codex-jsonl", "--tier2", "--budget-files", "500"), 0);
	GN_CHECK(requests.lines.at(0).contains(R"("tier2":true,"budgetFiles":500,)"));
}

GN_TEST("runs reembed against the explicitly configured local Ollama path") {
	Cli cli;
	cli.fetch = test::ollama();
	GN_CHECK_EQ(cli.run("reembed", "--model", "bge-m3"), 0);
	GN_CHECK(cli.output.contains("\"cardsReembedded\": 0"));
	(void)cli.insert_card();
	GN_CHECK_EQ(cli.run("reembed", "--model", "other-model"), 0);
	GN_CHECK_EQ(cli.output, std::string("{\n  \"model\": \"other-model\",\n  \"dimension\": 1024,\n  \"cardsReembedded\": 1\n}\n"));
}

//--- C++ 版で足したケース ------------------------------------------------------------------------------

GN_TEST("categorize --missing は分類の無いカードを埋め、全部の失敗だけを 1 で返す") {
	Cli cli;
	(void)cli.insert_card();
	GN_CHECK_EQ(cli.run("categorize", "--missing"), 1);
	GN_CHECK(cli.printed().find("failed")->as_number() == 1.0);
	cli.label = "general";
	GN_CHECK_EQ(cli.run("categorize", "--missing"), 0);
	GN_CHECK(cli.output.starts_with("[categorize] 1 card(s) without a category\n"));
	GN_CHECK_EQ(json::stringify(cli.printed()), std::string(R"({"scanned":1,"categorized":1,"failed":0})"));
	GN_CHECK_EQ(cli.run("categorize", "--missing"), 0);
	GN_CHECK_EQ(json::stringify(cli.printed()), std::string(R"({"scanned":0,"categorized":0,"failed":0})"));
}

GN_TEST("seats propose は席の案を作り、残りの数を添える") {
	Cli cli;
	const std::string id = cli.insert_card();
	GN_CHECK_EQ(cli.run("seats", "propose", "--limit", "5"), 1);
	cli.label = "quality";
	GN_CHECK_EQ(cli.run("seats", "propose"), 0);
	GN_CHECK(cli.output.starts_with("[seats] 1/1 " + id + " -> quality\n"));
	GN_CHECK_EQ(json::stringify(cli.printed()),
		std::string(R"({"scanned":1,"proposed":1,"failed":0,"coverage":{"activeCards":1,"seated":0,"confirmedNoSeat":0,"pendingProposals":1}})"));
}

GN_TEST("outcome followup と propose は無効なら理由を出して 1 を返す") {
	Cli cli;
	GN_CHECK_EQ(cli.run("outcome", "followup"), 1);
	GN_CHECK(cli.output.contains("[outcome] "));
	GN_CHECK_EQ(cli.run("outcome", "propose"), 1);
	GN_CHECK(cli.output.contains("outcome.lifelog.enabled is false"));
	GN_CHECK_THROWS_WITH(cli.run("outcome", "propose", "--card", "c", "--limit", "1"), std::exception, "does not accept --card with --limit");
	GN_CHECK_THROWS_WITH(cli.run("outcome", "correct", "c", "--by", "km"), std::exception, "--verdict is required");
	GN_CHECK_THROWS_WITH(cli.run("outcome", "confirm", "c", "--by", "km", "--verdict", "match"), std::exception, "Unknown option '--verdict'");
}

GN_TEST("outcome propose は行動ログを読み、手がかりが無ければ案を作らない") {
	Cli cli;
	constexpr std::int64_t DAY = 24LL * 60 * 60 * 1'000;
	const std::string id = cli.insert_card("public", 100 * DAY);
	std::string config = R"({"port":4230,"dataDir":"./data","embedding":{"baseUrl":"http://127.0.0.1:11434","model":"bge-m3","dim":1024,"numGpu":null},)"
						 R"("distill":{"backend":"ollama","model":"u","sensitiveCheckModel":"u","ollamaModel":"local"},"outcome":{"lifelog":{"enabled":true}},"sources":)"
		+ std::string(test::SOURCES_NONE) + "}";
	const std::string none = R"("memoriaBaseUrl":null)";
	config.replace(config.find(none), none.size(), R"("memoriaBaseUrl":"http://127.0.0.1:5180")");
	cli.installation.write("genius.config.json", config);
	cli.clock = [] { return 115 * DAY; };
	test::FakeLifelogServices services;
	cli.fetch = services.fetch();
	GN_CHECK_EQ(cli.run("outcome", "propose", "--limit", "3"), 0);
	GN_CHECK_EQ(json::stringify(cli.printed()), std::string(R"({"proposed":0,"unknown":1,"failed":0})"));
	GN_CHECK(services.count("127.0.0.1:5180") > 0);
	GN_CHECK_EQ(cli.run("outcome", "propose", "--card", id), 0);
	GN_CHECK_EQ(json::stringify(cli.printed()), std::string(R"({"proposal":null})"));
}

GN_TEST("動いているサーバに対して、検索・評価・outcome・席・案のコマンドが通る") {
	Cli cli;
	const std::string id = cli.insert_card("public");
	cli.fetch = test::ollama();
	GN_CHECK_EQ(cli.run("reembed", "--model", "bge-m3"), 0);
	cli.label = "quality";
	GN_CHECK_EQ(cli.run("seats", "propose"), 0);

	test::Warnings warnings;
	runtime::GeniusRuntime genius(test::options_for(cli.installation, cli.schema, test::ollama(), warnings));
	runtime::HttpTransport server(genius.app());
	const int port = server.listen(0, "127.0.0.1");
	cli.environment = { { "GENIUS_BASE_URL", "http://127.0.0.1:" + std::to_string(port) } };
	cli.fetch = {};	//本物の portus::fetch

	GN_CHECK_EQ(cli.run("query", "何か", "--visibility", "public", "-k", "3"), 0);
	const Value found = cli.printed();
	const Value& card = found.find("cards")->as_array().at(0);
	GN_CHECK_EQ(card.find("id")->as_string(), id);
	GN_CHECK(card.find("decidedBy") != nullptr);	//今のサーバの形のまま読める
	GN_CHECK_EQ(cli.run("stats"), 0);
	GN_CHECK_EQ(cli.run("feedback", id, "good", "--note", "役に立った", "--source", "cli"), 0);
	GN_CHECK(cli.printed().find("summary")->find("good")->as_number() == 1.0);
	GN_CHECK_EQ(cli.run("outcome", "set", id, "--verdict", "match", "--adopted", "採用", "--result", "うまくいった", "--by", "km"), 0);
	GN_CHECK_EQ(cli.run("outcome", "get", id), 0);
	GN_CHECK(cli.output.contains("\"recordedVia\": \"cli\""));
	GN_CHECK_EQ(cli.run("outcome", "stats", "--from", "2020-01-01T00:00:00+09:00"), 0);
	GN_CHECK_EQ(cli.run("outcome", "proposals", "--status", "proposed"), 0);
	GN_CHECK_EQ(json::stringify(cli.printed()), std::string(R"({"proposals":[]})"));
	GN_CHECK_THROWS_WITH(cli.run("outcome", "confirm", id, "--by", "km"), std::runtime_error, "Genius API request failed with HTTP 409");
	GN_CHECK_EQ(cli.run("seats", "list", "--status", "proposed"), 0);
	GN_CHECK_EQ(cli.run("seats", "confirm", id, "--seat", "team", "--by", "km"), 0);
	GN_CHECK(cli.output.contains("\"decidedSeat\": \"team\""));
	GN_CHECK_THROWS_WITH(cli.run("seats", "reject", id, "--by", "km"), std::runtime_error, "HTTP 409");
	GN_CHECK_THROWS_WITH(cli.run("outcome", "get", "missing"), std::runtime_error, "HTTP 404");
	server.close();
}

GN_TEST("使い方を出す") {
	Cli cli;
	GN_CHECK_EQ(cli.run(), 1);
	GN_CHECK(cli.output.starts_with("Usage:\n"));
	GN_CHECK_EQ(cli.run("--help"), 0);
	GN_CHECK_THROWS_WITH(cli.run("nothing"), std::exception, "Unknown command: nothing\nUsage:");
}

GN_TEST_MAIN()
