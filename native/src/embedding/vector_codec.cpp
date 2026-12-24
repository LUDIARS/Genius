// Domain: embedding
//@spec clone_vec — ベクトル索引
#include "embedding/vector_codec.hpp"

#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

namespace gn::embedding {

//double を float32 へ。C++ では float の範囲外の値の変換は未定義なので、IEEE の最近接丸めを自分で行う:
//FLT_MAX と次の値 (2^128) の中点以上は ±Infinity、それ未満で FLT_MAX を超えるものは ±FLT_MAX
float to_float32(double value) {
	constexpr double max = std::numeric_limits<float>::max();
	const double halfway = max + std::ldexp(1.0, 103);	//FLT_MAX + 半 ulp (2^104 / 2)
	const double magnitude = std::fabs(value);
	if (magnitude >= halfway) return std::copysign(std::numeric_limits<float>::infinity(), static_cast<float>(value > 0 ? 1 : -1));
	if (magnitude > max) return std::copysign(std::numeric_limits<float>::max(), static_cast<float>(value > 0 ? 1 : -1));
	return static_cast<float>(value);
}

namespace {

void write_le(std::uint8_t* out, float value) {
	const auto bits = std::bit_cast<std::uint32_t>(value);
	for (int i = 0; i < 4; ++i) out[i] = static_cast<std::uint8_t>(bits >> (8 * i));
}

float read_le(const std::uint8_t* in) {
	std::uint32_t bits = 0;
	for (int i = 0; i < 4; ++i) bits |= static_cast<std::uint32_t>(in[i]) << (8 * i);
	return std::bit_cast<float>(bits);
}

}

void validate_vector(const Vector& vector, int dimension, std::string_view label) {
	if (dimension < 0 || vector.size() != static_cast<std::size_t>(dimension)) {
		throw EmbeddingError(std::string(label) + " dimension mismatch: expected " + std::to_string(dimension) + ", received " +
			std::to_string(vector.size()));
	}
	for (std::size_t i = 0; i < vector.size(); ++i) {
		if (!std::isfinite(vector[i])) throw EmbeddingError(std::string(label) + "[" + std::to_string(i) + "] must be a finite number");
	}
}

std::vector<std::uint8_t> encode_vector(const Vector& vector, int dimension) {
	validate_vector(vector, dimension);
	std::vector<std::uint8_t> encoded(vector.size() * 4);
	for (std::size_t i = 0; i < vector.size(); ++i) write_le(encoded.data() + 4 * i, to_float32(vector[i]));
	return encoded;
}

Vector decode_vector(const std::vector<std::uint8_t>& encoded, int dimension) {
	const std::size_t expected = static_cast<std::size_t>(dimension) * 4;
	if (dimension < 0 || encoded.size() != expected) {
		throw EmbeddingError("Cached embedding byte length mismatch: expected " + std::to_string(expected) + ", received " +
			std::to_string(encoded.size()));
	}
	Vector vector(static_cast<std::size_t>(dimension));
	for (std::size_t i = 0; i < vector.size(); ++i) vector[i] = static_cast<double>(read_le(encoded.data() + 4 * i));
	validate_vector(vector, dimension, "cached embedding");
	return vector;
}

}
