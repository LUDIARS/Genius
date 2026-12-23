//設定ファイルから全部を組み立てた runtime (test/runtime/create-runtime.test.ts の移植と、C++ 版で足した通しの確認)
//  Ollama は差し替えた fetch、LLM は決まった答えを返す偽物。DB・ファイル・ingest のスレッドは本物
#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

#include "check.hpp"
#include "embedding/pg_model_registry.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "pg/values.hpp"
#include "pg_migrated_session.hpp"
#include "questions/pg_question_repository.hpp"
#include "runtime/genius_runtime.hpp"
#include "temp_dir.hpp"

using namespace gn;
using json::Value;

namespace {

constexpr const char* SOURCES_NONE =
	R"({"memoryDir":null,"sessionLogsDir":null,"channelArchivesDir":null,"reviewDir":null,"claudeProjectsDir":null,"codexSessionsDir":null,"memoriaBaseUrl":null})";

//ingest の run のスレッドからも書かれる
struct Warnings {
	std::mutex mutex;
	std::vector<std::string> lines;

	log::WarningSink sink() {
		return [this](const std::string& line) {
			const std::scoped_lock lock(mutex);
			lines.push_back(line);
		};
	}
	std::string joined() {
		const std::scoped_lock lock(mutex);
		std::string out;
		for (const std::string& line : lines) out += line + "\n";
		return out;
	}
};

struct Installation {
	test::TempDir directory;
	std::string config_path = directory.file("genius.config.json");

	explicit Installation(const std::string& model = "bge-m3", const std::string& sources = SOURCES_NONE) {
		write("prompts/distill.md", "Distill the document.\n{{category-vocabulary}}\n");
		write_config(model, sources);
	}
	void write(const std::string& name, const std::string& text) const {
		const std::filesystem::path path = directory.path() / name;
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << text;
	}
	void write_config(const std::string& model, const std::string& sources) const {
		write("genius.config.json", R"({"port":4230,"dataDir":"./data","embedding":{"baseUrl":"http://127.0.0.1:11434","model":")" + model
			+ R"(","dim":1024,"numGpu":null},"distill":{"backend":"ollama","model":"unused","sensitiveCheckModel":"unused","ollamaModel":"local-distill"},)"
			+ R"("sources":)" + sources + "}");
	}
};

portus::FetchResponse response(int status, std::string body) {
	portus::FetchResponse out;
	out.status = status;
	out.body = std::move(body);
	return out;
}

//Ollama の /api/tags と /api/embed。どの文も同じ点に置く
net::Fetch ollama(std::atomic<int>* embeds = nullptr) {
	return [embeds](const std::string& url, const portus::FetchRequest& request) {
		if (url.ends_with("/api/tags")) return response(200, R"({"models":[{"name":"bge-m3:latest"},{"name":"other-model:latest"}]})");
		if (!url.ends_with("/api/embed")) return response(404, "{}");
		if (embeds != nullptr) ++*embeds;
		std::string vector = "[1";
		for (int i = 1; i < 1024; ++i) vector += ",0";
		vector += "]";
		std::string all;
		const Value body = json::parse(request.body);
		for (std::size_t i = 0; i < body.find("input")->as_array().size(); ++i) all += (all.empty() ? "" : ",") + vector;
		return response(200, R"({"model":")" + body.find("model")->as_string() + R"(","embeddings":[)" + all + "]}");
	};
}

class ScriptedLlm final : public distill::DistillLlm {
public:
	void assert_ready() override {}
	std::string complete(const distill::DistillCompletionRequest& request) override {
		if (request.purpose == distill::DistillPurpose::cards) {
			return R"({"cards":[{"domain":"work","visibility":"sensitive","category":"general","situation":"s","judgment":"j","rationale":"r","tags":["t"],"confidence":0.95}]})";
		}
		if (request.purpose == distill::DistillPurpose::answer_shaping) return R"({"situation":"s2","judgment":"j2","rationale":"r2","tags":["interview"]})";
		throw std::runtime_error("unexpected purpose");
	}
};

runtime::RuntimeOptions options_for(const Installation& installation, const test::TestSchema& schema, net::Fetch fetch, Warnings& warnings) {
	runtime::RuntimeOptions options;
	options.config.config_path = installation.config_path;
	options.config.environment = config::fixed_environment({});
	options.pool = schema.pool({ .capacity = runtime::RUNTIME_POOL_CAPACITY });
	options.llm = std::make_unique<ScriptedLlm>();
	options.fetch = std::move(fetch);
	options.warning_sink = warnings.sink();
	return options;
}

struct Reply {
	int status = 0;
	Value body;
};

Reply send(const runtime::GeniusRuntime& runtime, const std::string& method, const std::string& path, const std::string& body = "") {
	api::ApiRequest request;
	request.method = method;
	request.path = path;
	request.content_type = "application/json";
	request.body = body;
	const api::ApiResponse response = runtime.app().handle(std::move(request));
	return { response.status, json::parse(response.body) };
}

std::int64_t count(const test::TestSchema& schema, const std::string& table) {
	const auto pool = schema.pool({ .capacity = 1 });
	pg::Session session(*pool);
	return pg::required_int(session.query("SELECT count(*) FROM " + table).at(0), 0, "count");
}

}

GN_TEST("does not persist the initial active model when embedding readiness fails") {
	const test::TestSchema schema;
	const Installation installation;
	Warnings warnings;
	const net::Fetch failing = [](const std::string& url, const portus::FetchRequest&) {
		if (url.ends_with("/api/tags")) return response(200, R"({"models":[{"name":"bge-m3:latest"}]})");
		return response(500, "configured runner is unavailable");
	};
	GN_CHECK_THROWS_WITH(runtime::GeniusRuntime(options_for(installation, schema, failing, warnings)), std::exception, "Ollama request failed with HTTP 500");
	GN_CHECK_EQ(count(schema, "embedding_meta"), std::int64_t{ 0 });
}

//C++ 版で足したケース
GN_TEST("最初の起動で確かめたモデルを登録し、設定のモデルが変わっても登録済みのものを使い続ける") {
	const test::TestSchema schema;
	Installation installation;
	Warnings warnings;
	{
		runtime::GeniusRuntime first(options_for(installation, schema, ollama(), warnings));
		GN_CHECK_EQ(first.embedder().model(), std::string("bge-m3"));
	}
	installation.write_config("other-model", SOURCES_NONE);
	runtime::GeniusRuntime second(options_for(installation, schema, ollama(), warnings));
	GN_CHECK_EQ(second.embedder().model(), std::string("bge-m3"));
	GN_CHECK_EQ(count(schema, "embedding_meta"), std::int64_t{ 1 });
}

GN_TEST("無効な連携は理由を 1 行ずつ出す") {
	const test::TestSchema schema;
	const Installation installation;
	Warnings warnings;
	const runtime::GeniusRuntime runtime(options_for(installation, schema, ollama(), warnings));
	const std::string lines = warnings.joined();
	for (const char* expected : { "[elegantia] antipattern registration is disabled (elegantia.enabled is false)",
			 "[sessions] ended-session discard is disabled (notify.concordiaBaseUrl is null)", "[questions] Discord questions are disabled",
			 "[notify] Concordia run notification is disabled (notify.concordiaBaseUrl is null)", "outcome" }) {
		if (!lines.contains(expected)) throw test::Failure(std::string("missing warning: ") + expected + "\n" + lines);
	}
}

GN_TEST("蒸留の prompt が読めなければ起動しない") {
	const test::TestSchema schema;
	const Installation installation;
	std::filesystem::remove(installation.directory.path() / "prompts" / "distill.md");
	Warnings warnings;
	GN_CHECK_THROWS_WITH(runtime::GeniusRuntime(options_for(installation, schema, ollama(), warnings)), std::runtime_error, "Failed to read distillation prompt");
}

GN_TEST("HTTP から ingest を始め、できたカードを検索でき、logs/ingest.jsonl に残る") {
	const test::TestSchema schema;
	std::string sources = SOURCES_NONE;
	sources.replace(sources.find("null"), 4, R"("./memory")");
	const Installation installation("bge-m3", sources);
	installation.write("memory/note.md", "---\nname: note\ndescription: d\n---\nAlways keep the reversible option.\n");
	Warnings warnings;
	std::string run_id;
	{
		runtime::GeniusRuntime runtime(options_for(installation, schema, ollama(), warnings));
		const Reply started = send(runtime, "POST", "/api/clone/ingest/run", R"({"sources":["memory"]})");
		GN_CHECK_EQ(started.status, 202);
		run_id = started.body.find("id")->as_string();
		GN_CHECK_EQ(send(runtime, "POST", "/api/clone/ingest/run", R"({"sources":["review"]})").status, 400);
		runtime.wait_for_idle();
		const Reply finished = send(runtime, "GET", "/api/clone/ingest/runs/" + run_id);
		GN_CHECK_EQ(finished.body.find("status")->as_string(), std::string("completed"));
		GN_CHECK_EQ(finished.body.find("cardsCreated")->as_number(), 1.0);
		const Reply found = send(runtime, "POST", "/api/clone/query", R"({"text":"anything","k":3})");
		const Value& card = found.body.find("cards")->as_array().at(0);
		GN_CHECK_EQ(card.find("judgment")->as_string(), std::string("j"));
		GN_CHECK(card.find("sourceRef")->as_string().starts_with("memory:"));
		GN_CHECK_EQ(send(runtime, "GET", "/readyz").status, 200);
	}
	std::ifstream log(installation.directory.path() / "logs" / "ingest.jsonl");
	std::string line;
	int completed = 0;
	while (std::getline(log, line)) completed += line.contains(run_id) && line.contains(R"("event":"run-completed")") ? 1 : 0;
	GN_CHECK_EQ(completed, 1);
}

GN_TEST("answers over HTTP and reports a closed question as a conflict") {
	const test::TestSchema schema;
	const Installation installation;
	Warnings warnings;
	runtime::GeniusRuntime runtime(options_for(installation, schema, ollama(), warnings));
	std::string id;
	{
		const auto pool = schema.pool({ .capacity = 1 });
		pg::Session session(*pool);
		questions::GeneratedQuestion question;
		question.question = "Which option?";
		question.context = "Both work";
		question.category = "general";
		question.domain = "work";
		question.visibility = "sensitive";
		question.gap_kind = "category-gap";
		question.targets.push_back({ .kind = "category", .id = "general" });
		id = questions::PgQuestionRepository(session).create_open(question, 10).id;
	}
	const std::string answer = "/api/clone/questions/" + id + "/answer";
	GN_CHECK_EQ(send(runtime, "GET", "/api/clone/questions").body.find("questions")->as_array().size(), std::size_t{ 1 });
	GN_CHECK_EQ(send(runtime, "POST", answer, R"({"text":"Take the reversible option"})").status, 201);
	GN_CHECK_EQ(send(runtime, "POST", answer, R"({"text":"Second try"})").status, 409);
	GN_CHECK_EQ(send(runtime, "POST", "/api/clone/questions/NOPE/dismiss", "{}").status, 404);
}

GN_TEST_MAIN()
