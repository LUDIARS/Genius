// Domain: embedding
#pragma once
//embedding_meta で「今どの埋め込みモデルを使っているか」を持つ (src/embedding/model-registry.ts の移植)
//  設定のモデル・次元が保存済みの active と違えば EmbeddingError (黙って混ぜない。入れ替えは reembed で行う)
#include <optional>
#include <string>

#include <lapilli/sqlite.hpp>

#include "embedding/types.hpp"

namespace gn::embedding {

class EmbeddingModelRegistry {
public:
	explicit EmbeddingModelRegistry(lapilli::sqlite::Database& database) : database_(database) {}

	std::optional<ActiveEmbeddingModel> get_active();	//2 つ以上 active なら EmbeddingError
	ActiveEmbeddingModel ensure_active(const std::string& model, int dimension);
	void activate(const std::string& model, int dimension);	//ほかを外して、これを active にする

private:
	lapilli::sqlite::Database& database_;
};

}
