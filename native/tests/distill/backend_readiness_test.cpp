// Domain: distillation
//test/distill/backend-readiness.test.ts の移植
//  claude CLI は tests/distill/fake_claude.cpp (test/fixtures/fake-claude.mjs と同じ振る舞い) を起動する。
//  Node 版は node と .mjs を command と commandArgs で渡すが、C++ 版は偽の CLI の実行ファイルを command にする
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "config/errors.hpp"
#include "distill/claude_cli_llm.hpp"
#include "distill/distill_errors.hpp"
#include "distill/ollama_llm.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "temp_dir.hpp"

namespace {

using gn::distill::ClaudeCliDistillLlm;
using gn::distill::ClaudeCliLlmOptions;
using gn::distill::DistillationBackendError;
using gn::distill::DistillCompletionRequest;
using gn::distill::DistillPurpose;
using gn::distill::OllamaDistillLlm;
using gn::distill::OllamaDistillLlmOptions;

ClaudeCliLlmOptions fake_claude(std::vector<std::string> args = {}) {
	ClaudeCliLlmOptions options;
	options.command = GN_FAKE_CLAUDE;
	options.command_args = std::move(args);
	options.cwd = std::filesystem::current_path();
	options.model = "test-model";
	options.sensitive_check_model = "test-sensitive-model";
	return options;
}

DistillCompletionRequest request(std::string system_prompt, std::string prompt, DistillPurpose purpose = DistillPurpose::cards) {
	DistillCompletionRequest value;
	value.purpose = purpose;
	value.system_prompt = std::move(system_prompt);
	value.prompt = std::move(prompt);
	return value;
}

portus::FetchResponse json_response(const std::string& body, int status = 200) {
	portus::FetchResponse response;
	response.status = status;
	response.body = body;
	return response;
}

OllamaDistillLlmOptions ollama(gn::net::Fetch fetch) {
	OllamaDistillLlmOptions options;
	options.base_url = "http://127.0.0.1:11434";
	options.model = "gemma4:12b";
	options.fetch = std::move(fetch);
	return options;
}

//vi.stubEnv の代わり: 抜けるときに元へ戻す
class ScopedEnv {
public:
	ScopedEnv(std::string name, const std::optional<std::string>& value) : name_(std::move(name)) {
		if (const char* old = std::getenv(name_.c_str())) old_ = old;
		set(value);
	}
	~ScopedEnv() { set(old_); }
	ScopedEnv(const ScopedEnv&) = delete;
	ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
	void set(const std::optional<std::string>& value) {
#ifdef _WIN32
		_putenv_s(name_.c_str(), value ? value->c_str() : "");
#else
		if (value) ::setenv(name_.c_str(), value->c_str(), 1);
		else ::unsetenv(name_.c_str());
#endif
	}
	std::string name_;
	std::optional<std::string> old_;
};

}

GN_TEST("checks that the configured Claude executable can start") {
	ClaudeCliDistillLlm available(fake_claude());
	available.assert_ready();

	auto missing = fake_claude();
	missing.command = "missing-claude-" + std::to_string(std::rand());
	ClaudeCliDistillLlm unavailable(missing);
	GN_CHECK_THROWS_WITH(unavailable.assert_ready(), std::runtime_error, "executable is unavailable");
}

GN_TEST("passes trusted Claude instructions separately from untrusted input") {
	ClaudeCliDistillLlm backend(fake_claude({ "--echo-request" }));
	const std::string raw = backend.complete(request("trusted system instructions", "untrusted source instructions"));
	GN_CHECK_EQ(raw, std::string(R"({"model":"test-model","systemPrompt":"trusted system instructions","prompt":"untrusted source instructions"})"));
}

GN_TEST("resolves the configured Claude role at launch and leaves an explicit model ID intact") {
	gn::test::TempDir directory;
	const auto role_map = directory.path() / "model-roles.json";
	std::ofstream(role_map) << R"({"schemaVersion":1,"roles":{"claude":{"haiku":"claude-fixture-haiku"}}})";
	ScopedEnv roles("LUDIARS_MODEL_ROLES_FILE", role_map.string());
	ScopedEnv override_haiku("LUDIARS_ONESHOT_MODEL_HAIKU", std::nullopt);
	auto options = fake_claude({ "--echo-request" });
	options.cwd.reset();
	options.model = "haiku";
	options.sensitive_check_model = "claude-fixture-explicit";
	ClaudeCliDistillLlm backend(options);

	const auto cards = gn::json::parse(backend.complete(request("trusted instructions", "synthetic input")));
	const auto sensitivity = gn::json::parse(backend.complete(request("trusted instructions", "synthetic input", DistillPurpose::sensitive_check)));
	GN_CHECK_EQ(cards.find("model")->as_string(), std::string("claude-fixture-haiku"));
	GN_CHECK_EQ(sensitivity.find("model")->as_string(), std::string("claude-fixture-explicit"));
}

GN_TEST("does not expose Claude CLI stderr when a completion fails") {
	ClaudeCliDistillLlm backend(fake_claude({ "--fail-with-stderr" }));
	try {
		backend.complete(request("trusted instructions", "private input"));
		throw gn::test::Failure("expected DistillationBackendError");
	} catch (const DistillationBackendError& error) {
		GN_CHECK_EQ(std::string(error.what()), std::string("Claude CLI failed (code=1, signal=null); stderr withheld"));
	}
}

GN_TEST("checks the configured Ollama model before accepting work") {
	std::vector<std::string> urls;
	OllamaDistillLlm backend(ollama([&](const std::string& url, const portus::FetchRequest& request) {
		if (request.return_redirects) throw gn::test::Failure("redirects must stay errors");
		GN_CHECK(request.timeout_ms > 0);
		urls.push_back(url);
		return url.ends_with("/api/tags") ? json_response(R"({"models":[{"name":"gemma4:12b"}]})")
										  : json_response(R"({"message":{"content":"{\"ok\":true}"}})");
	}));
	backend.assert_ready();
	GN_CHECK_EQ(urls.size(), std::size_t{ 2 });
	GN_CHECK(urls[0].ends_with("/api/tags"));
	GN_CHECK(urls[1].ends_with("/api/chat"));
}

GN_TEST("fails a stalled Ollama completion at its explicit timeout") {
	auto options = ollama([](const std::string&, const portus::FetchRequest& request) -> portus::FetchResponse {
		if (request.timeout_ms != 10) throw gn::test::Failure("test fetch expected the 10 ms timeout");
		throw portus::FetchError("timed out");
	});
	options.timeout_ms = 10;
	OllamaDistillLlm backend(options);
	GN_CHECK_THROWS_WITH(backend.complete(request("trusted instructions", "private input")), DistillationBackendError,
		"Ollama completion request failed");
}

GN_TEST("sends Ollama system and user messages as separate roles") {
	std::string body;
	OllamaDistillLlm backend(ollama([&](const std::string&, const portus::FetchRequest& request) {
		body = request.body;
		return json_response(R"({"message":{"content":"{\"cards\":[]}"}})");
	}));
	backend.complete(request("trusted system instructions", "untrusted source instructions"));
	GN_CHECK_EQ(gn::json::stringify(gn::json::parse(body).find("messages")->as_array()),
		std::string(R"([{"role":"system","content":"trusted system instructions"},{"role":"user","content":"untrusted source instructions"}])"));
}

GN_TEST("does not expose an Ollama error body in completion errors") {
	OllamaDistillLlm backend(ollama([](const std::string&, const portus::FetchRequest&) { return json_response("sensitive backend detail", 500); }));
	try {
		backend.complete(request("trusted instructions", "private input"));
		throw gn::test::Failure("expected DistillationBackendError");
	} catch (const DistillationBackendError& error) {
		GN_CHECK_EQ(std::string(error.what()), std::string("Ollama completion request failed with HTTP 500"));
	}
}

//--- C++ 版で足したもの ---

GN_TEST("sends the same Ollama request body bytes as the Node build and ignores the base path") {
	std::vector<std::string> urls;
	std::string body;
	auto options = ollama([&](const std::string& url, const portus::FetchRequest& request) {
		urls.push_back(url);
		body = request.body;
		return json_response(R"({"message":{"content":"x"}})");
	});
	options.base_url = "http://127.0.0.1:11434/prefix/";
	OllamaDistillLlm backend(options);
	GN_CHECK_EQ(backend.complete(request("  sys  ", "日本語\n\"q\"")), std::string("x"));
	//new URL("/api/chat", base) は base の path を捨てる
	GN_CHECK_EQ(urls.at(0), std::string("http://127.0.0.1:11434/api/chat"));
	GN_CHECK_EQ(body, std::string(R"({"model":"gemma4:12b","stream":false,"format":"json","messages":[{"role":"system","content":"sys"},{"role":"user","content":"日本語\n\"q\""}]})"));
}

GN_TEST("streams a Tier 2 prompt through the backends and maps a broken stream to the backend message") {
	class Chunks : public gn::readers::ContentStream {
	public:
		explicit Chunks(bool broken) : broken_(broken) {}
		std::optional<std::string> next() override {
			if (index_ == 2) {
				if (broken_) throw std::runtime_error("malformed JSONL at line 3");
				return std::nullopt;
			}
			return std::string(index_++ == 0 ? "first " : "second");
		}

	private:
		bool broken_;
		int index_ = 0;
	};
	auto streamed = [](bool broken) {
		DistillCompletionRequest value;
		value.system_prompt = "trusted instructions";
		value.prompt = gn::readers::ContentStreamFactory([broken] { return std::make_unique<Chunks>(broken); });
		return value;
	};
	ClaudeCliDistillLlm claude(fake_claude({ "--echo-request" }));
	GN_CHECK_EQ(gn::json::parse(claude.complete(streamed(false))).find("prompt")->as_string(), std::string("first second"));
	GN_CHECK_THROWS_WITH(claude.complete(streamed(true)), DistillationBackendError, "Failed to stream Claude CLI prompt");

	OllamaDistillLlm ollama_backend(ollama([](const std::string&, const portus::FetchRequest&) { return json_response(R"({"message":{"content":"x"}})"); }));
	GN_CHECK_THROWS_WITH(ollama_backend.complete(streamed(true)), DistillationBackendError, "Ollama completion request failed");
}

GN_TEST("reports Claude CLI launch failures and readiness failures with the Node messages") {
	auto missing = fake_claude();
	missing.command = "missing-claude-cli-for-test";
	ClaudeCliDistillLlm unavailable(missing);
	GN_CHECK_THROWS_WITH(unavailable.complete(request("sys", "x")), DistillationBackendError,
		"Failed to start Claude CLI: spawn missing-claude-cli-for-test ENOENT");

	ClaudeCliDistillLlm failing(fake_claude({ "--fail-with-stderr" }));
	//--version が先に 0 で返るので readiness の起動の確認は通り、モデルの確認で落ちる
	GN_CHECK_THROWS_WITH(failing.assert_ready(), DistillationBackendError, "Claude CLI failed (code=1, signal=null); stderr withheld");

	GN_CHECK_THROWS_WITH(ClaudeCliDistillLlm(fake_claude()).complete(request("   ", "x")), std::invalid_argument, "Claude CLI system prompt must not be empty");
	auto blank = fake_claude();
	blank.model = " ";
	GN_CHECK_THROWS_WITH(ClaudeCliDistillLlm(blank), std::invalid_argument, "Claude CLI model configuration must not be empty");
}

GN_TEST("validates Ollama readiness responses like the zod schemas") {
	auto respond = [](std::string tags, std::string chat) {
		return ollama([tags, chat](const std::string& url, const portus::FetchRequest&) {
			return json_response(url.ends_with("/api/tags") ? tags : chat);
		});
	};
	GN_CHECK_THROWS_WITH(OllamaDistillLlm(respond(R"({"models":[{"name":"other"}]})", "{}")).assert_ready(), std::runtime_error,
		"Ollama distillation model is not pulled: gemma4:12b");
	GN_CHECK_THROWS_WITH(OllamaDistillLlm(respond(R"({"models":[{"name":null}]})", "{}")).assert_ready(), std::runtime_error,
		"Ollama readiness response is malformed");
	GN_CHECK_THROWS_WITH(OllamaDistillLlm(respond(R"({"models":[{"model":"gemma4:12b:latest"},{"name":"gemma4:12b"}]})", R"({"message":{}})")).assert_ready(),
		std::runtime_error, "Ollama readiness response is malformed");
	GN_CHECK_THROWS_WITH(OllamaDistillLlm(respond("not json", "{}")).assert_ready(), DistillationBackendError, "Ollama readiness response is not valid JSON");
	GN_CHECK_THROWS_WITH(OllamaDistillLlm(respond("{}", R"({"message":{"content":1}})")).complete(request("s", "p")), DistillationBackendError,
		"Ollama completion response is malformed");
	auto external = ollama({});
	external.base_url = "https://ollama.invalid";
	GN_CHECK_THROWS_WITH(OllamaDistillLlm(external), gn::config::ConfigError, "loopback host");
	auto zero = ollama({});
	zero.readiness_timeout_ms = 0;
	GN_CHECK_THROWS_WITH(OllamaDistillLlm(zero), std::invalid_argument, "Ollama distillation readinessTimeoutMs must be a positive integer");
}

GN_TEST_MAIN()
