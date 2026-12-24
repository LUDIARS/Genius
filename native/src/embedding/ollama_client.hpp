// Domain: embedding
#pragma once
//ローカルの Ollama で埋め込みを作る (src/embedding/ollama-client.ts の移植)
//  loopback の URL だけを受ける (センシティブな本文を外へ出さない)。/api/tags でモデルを確かめ、/api/embed で埋め込む。
//  応答の本文はエラー文へ写さない (入力の本文が返ってくることがある)
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "embedding/types.hpp"
#include "json/value.hpp"
#include "net/fetch.hpp"

namespace gn::embedding {

struct OllamaEmbeddingClientOptions {
	std::string base_url;
	std::string model;
	std::int64_t dimension = 0;
	net::Fetch fetch;	//空なら portus::fetch
	std::optional<std::int64_t> timeout_ms;	//無ければ 30 秒
	//Ollama の GPU の層の数。無ければ daemon の設定のまま
	std::optional<std::int64_t> num_gpu;
	//Ollama の keep_alive ("30m"・"-1" など)。無ければ daemon の既定 (5 分)
	std::optional<std::string> keep_alive;
};

class OllamaEmbeddingClient : public EmbeddingClient {
public:
	//base_url が loopback でなければ config::ConfigError、ほかの不正は EmbeddingError
	explicit OllamaEmbeddingClient(OllamaEmbeddingClientOptions options);

	const std::string& model() const override { return model_; }
	int dimension() const override { return dimension_; }
	//モデルが pull 済みかを見てから、設定どおりの経路で 1 回埋め込む (GPU の runner の故障・次元の違いを起動時に見つける)
	void assert_ready() override;
	std::vector<Vector> embed(std::span<const std::string> texts) override;

private:
	json::Value request_json(const std::string& path, portus::FetchRequest request);

	std::string base_url_;
	std::string model_;
	int dimension_ = 0;
	net::Fetch fetch_;
	int timeout_ms_ = 0;
	std::optional<std::int64_t> num_gpu_;
	std::optional<std::string> keep_alive_;
};

}
