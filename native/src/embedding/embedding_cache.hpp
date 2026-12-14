#pragma once
//埋め込みの結果を (モデル・次元・形式の版・本文の SHA-256) で覚える (src/embedding/cache.ts の EmbeddingCache の移植)
//  壊れた blob は読み直さずに EmbeddingError (黙って計算し直さない)
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include <lapilli/sqlite.hpp>

#include "clock/now_ms.hpp"
#include "embedding/types.hpp"

namespace gn::embedding {

//本文の前処理か blob の符号化を変えたら上げる (Node 版と同じ値)
inline constexpr int EMBEDDING_CACHE_FORMAT_VERSION = 1;

//sha256(text) の 16 進 (小文字)
std::string embedding_text_hash(const std::string& text);

struct EmbeddingCacheWrite {
	std::string text;
	Vector vector;
};

struct EmbeddingCacheOptions {
	clock::Clock clock;
};

class EmbeddingCache {
public:
	explicit EmbeddingCache(lapilli::sqlite::Database& database, EmbeddingCacheOptions options = {});

	std::optional<Vector> get(const std::string& model, int dimension, const std::string& text);
	Vector require(const std::string& model, int dimension, const std::string& text);	//無ければ EmbeddingError
	void set(const std::string& model, int dimension, const std::string& text, const Vector& vector);
	//すべて検査してから 1 つのトランザクションで書く
	void set_many(const std::string& model, int dimension, std::span<const EmbeddingCacheWrite> entries);

private:
	lapilli::sqlite::Database& database_;
	clock::Clock clock_;
};

}
