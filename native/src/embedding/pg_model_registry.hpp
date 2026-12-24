// Domain: embedding
#pragma once
//embedding_meta で「今どの埋め込みモデルを使っているか」を持つ PostgreSQL 版 (embedding/model_registry の SQLite 版と同じ約束、PG-c)
#include <optional>
#include <string>

#include "embedding/types.hpp"
#include "pg/session.hpp"

namespace gn::embedding {

class PgEmbeddingModelRegistry {
public:
	explicit PgEmbeddingModelRegistry(pg::Session& session) : session_(session) {}

	std::optional<ActiveEmbeddingModel> get_active();	//2 つ以上 active なら EmbeddingError
	ActiveEmbeddingModel ensure_active(const std::string& model, int dimension);
	void activate(const std::string& model, int dimension);	//ほかを外して、これを active にする (1 つのトランザクション)

private:
	pg::Session& session_;
};

}
