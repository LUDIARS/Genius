// Domain: embedding
//@spec embedding_meta — 埋め込みモデル管理
#pragma once
//埋め込みの共通の型 (src/embedding/types.ts の移植)
//  埋め込みは常にローカル (Ollama)。センシティブなテキストを外部の embedding API へ送らない (CLAUDE.md)
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace gn::embedding {

using Vector = std::vector<double>;	//TS の number[] (保存は float32、vector_codec.hpp)

class EmbeddingError : public std::runtime_error {
public:
	explicit EmbeddingError(const std::string& message) : std::runtime_error(message) {}
};

struct ActiveEmbeddingModel {
	std::string model;
	int dimension = 0;

	bool operator==(const ActiveEmbeddingModel&) const = default;
};

//埋め込みを作る口。実体は Ollama のクライアント (W3)。テストでは偽物を渡す
class EmbeddingClient {
public:
	virtual ~EmbeddingClient() = default;
	virtual const std::string& model() const = 0;
	virtual int dimension() const = 0;
	virtual void assert_ready() = 0;
	virtual std::vector<Vector> embed(std::span<const std::string> texts) = 0;
};

}
