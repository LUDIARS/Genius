// Domain: embedding
#pragma once
//pgvector の text 形式 ("[1,2.5,...]") ⇔ Vector
//  値は SQLite 版 (vector_codec) と同じく float32 に丸めてから書く (Node の writeFloatLE と同じ丸め)。
//  丸めた結果が ±Infinity になる値は pgvector が受けないので EmbeddingError (SQLite 版は Infinity のまま保存する。意図した差)
#include <string>
#include <string_view>

#include "embedding/types.hpp"

namespace gn::embedding {

std::string pgvector_text(const Vector& vector, int dimension, std::string_view label = "embedding");
Vector parse_pgvector_text(const std::string& text, int dimension);	//読めなければ EmbeddingError

}
