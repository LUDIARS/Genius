// Domain: embedding
#pragma once
//ベクトルの検査と float32 リトルエンディアンへの符号化 (src/embedding/vector-codec.ts の移植)
//  Node 版と同じバイト列にする (vec0 の列と embedding_cache の blob を両方の版で読めるように)
#include <cstdint>
#include <string_view>
#include <vector>

#include "embedding/types.hpp"

namespace gn::embedding {

//次元が違う・有限でない値があれば EmbeddingError
void validate_vector(const Vector& vector, int dimension, std::string_view label = "embedding");
//double → float32 を Node の writeFloatLE と同じに丸める (範囲外は ±FLT_MAX か ±Infinity)
float to_float32(double value);
//double → float32 は Node の writeFloatLE と同じ丸め (float の範囲を超えるものは ±Infinity)
std::vector<std::uint8_t> encode_vector(const Vector& vector, int dimension);
Vector decode_vector(const std::vector<std::uint8_t>& encoded, int dimension);

}
