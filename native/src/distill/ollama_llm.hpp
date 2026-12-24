// Domain: distillation
#pragma once
//ローカルの Ollama を蒸留の LLM にする backend (src/distill/ollama-llm.ts の移植)
//  system と user を別々の role の message で送り、format は "json"。応答の本文はエラー文へ写さない
#include <cstdint>
#include <optional>
#include <string>

#include "distill/distill_llm.hpp"
#include "json/value.hpp"
#include "net/fetch.hpp"

namespace gn::distill {

struct OllamaDistillLlmOptions {
	std::string base_url;
	std::string model;
	net::Fetch fetch;	//空なら portus::fetch
	std::optional<std::int64_t> timeout_ms;				//無ければ 5 分
	std::optional<std::int64_t> readiness_timeout_ms;	//無ければ 2 分
};

class OllamaDistillLlm : public DistillLlm {
public:
	//base_url が loopback でなければ config::ConfigError、ほかの不正は std::invalid_argument
	explicit OllamaDistillLlm(OllamaDistillLlmOptions options);

	//モデルが pull 済みかを見て、1 回だけ短い JSON を出させる
	void assert_ready() override;
	std::string complete(const DistillCompletionRequest& request) override;

private:
	json::Value request_json(const std::string& path, portus::FetchRequest request, int timeout_ms, const std::string& operation);

	std::string origin_;	//base_url の scheme://host[:port] (Node 版は new URL("/api/...", base) で base の path を捨てる)
	std::string model_;
	net::Fetch fetch_;
	int timeout_ms_ = 0;
	int readiness_timeout_ms_ = 0;
};

}
