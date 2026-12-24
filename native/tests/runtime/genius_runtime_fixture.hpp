// Domain: service-runtime
#pragma once
//genius の runtime を組み立てるテストの枠: 一時の設定と prompt・差し替えた Ollama・決まった答えを返す LLM。DB は使い捨てのスキーマ
#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "json/parse.hpp"
#include "pg_test_database.hpp"
#include "runtime/genius_runtime.hpp"
#include "temp_dir.hpp"

namespace gn::test {

inline constexpr const char* SOURCES_NONE =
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
	TempDir directory;
	std::string config_path = directory.file("genius.config.json");

	explicit Installation(const std::string& model = "bge-m3", const std::string& sources = SOURCES_NONE, int port = 4230) {
		write("prompts/distill.md", "Distill the document.\n{{category-vocabulary}}\n");
		write_config(model, sources, port);
	}
	void write(const std::string& name, const std::string& text) const {
		const std::filesystem::path path = directory.path() / name;
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << text;
	}
	void write_config(const std::string& model, const std::string& sources, int port = 4230) const {
		write("genius.config.json", R"({"port":)" + std::to_string(port) + R"(,"dataDir":"./data","embedding":{"baseUrl":"http://127.0.0.1:11434","model":")" + model
			+ R"(","dim":1024,"numGpu":null},"distill":{"backend":"ollama","model":"unused","sensitiveCheckModel":"unused","ollamaModel":"local-distill"},)"
			+ R"("sources":)" + sources + "}");
	}
};

inline portus::FetchResponse response(int status, std::string body) {
	portus::FetchResponse out;
	out.status = status;
	out.body = std::move(body);
	return out;
}

//Ollama の /api/tags と /api/embed。どの文も同じ点に置く
inline net::Fetch ollama(std::atomic<int>* embeds = nullptr) {
	return [embeds](const std::string& url, const portus::FetchRequest& request) {
		if (url.ends_with("/api/tags")) return response(200, R"({"models":[{"name":"bge-m3:latest"},{"name":"other-model:latest"}]})");
		if (!url.ends_with("/api/embed")) return response(404, "{}");
		if (embeds != nullptr) ++*embeds;
		std::string vector = "[1";
		for (int i = 1; i < 1024; ++i) vector += ",0";
		vector += "]";
		std::string all;
		const json::Value body = json::parse(request.body);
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

inline runtime::RuntimeOptions options_for(const Installation& installation, const TestSchema& schema, net::Fetch fetch, Warnings& warnings) {
	runtime::RuntimeOptions options;
	options.config.config_path = installation.config_path;
	options.config.environment = config::fixed_environment({});
	options.pool = schema.pool({ .capacity = runtime::RUNTIME_POOL_CAPACITY });
	options.llm = std::make_unique<ScriptedLlm>();
	options.fetch = std::move(fetch);
	options.warning_sink = warnings.sink();
	return options;
}

}
