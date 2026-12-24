// Domain: embedding
#include "embedding/pg_vector_text.hpp"

#include <charconv>
#include <cmath>
#include <system_error>

#include "embedding/vector_codec.hpp"

namespace gn::embedding {

std::string pgvector_text(const Vector& vector, int dimension, std::string_view label) {
	validate_vector(vector, dimension, label);
	std::string out = "[";
	out.reserve(vector.size() * 12 + 2);
	char buffer[32];
	for (std::size_t i = 0; i < vector.size(); ++i) {
		const float value = to_float32(vector[i]);
		if (!std::isfinite(value)) {
			throw EmbeddingError(std::string(label) + "[" + std::to_string(i) + "] does not fit in float32 (pgvector refuses infinity)");
		}
		const auto [ptr, error] = std::to_chars(buffer, buffer + sizeof buffer, value);
		if (error != std::errc{}) throw EmbeddingError("could not format an embedding value");
		if (i > 0) out += ',';
		out.append(buffer, ptr);
	}
	return out + "]";
}

Vector parse_pgvector_text(const std::string& text, int dimension) {
	if (text.size() < 2 || text.front() != '[' || text.back() != ']') throw EmbeddingError("pgvector value is not a bracketed list");
	Vector vector;
	const char* cursor = text.data() + 1;
	const char* end = text.data() + text.size() - 1;
	while (cursor < end) {
		float value = 0;
		const auto [ptr, error] = std::from_chars(cursor, end, value);
		if (error != std::errc{}) throw EmbeddingError("pgvector value has a malformed number");
		vector.push_back(static_cast<double>(value));
		cursor = ptr;
		if (cursor < end) {
			if (*cursor != ',') throw EmbeddingError("pgvector value has a malformed separator");
			++cursor;
		}
	}
	validate_vector(vector, dimension, "stored embedding");
	return vector;
}

}
