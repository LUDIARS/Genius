// Domain: embedding
//@spec SPEC-GENIUS-NATIVE-FUZZ
//DB から読むベクトル (記憶の blob と、pgvector の text)
#include <algorithm>

#include "embedding/pg_vector_text.hpp"
#include "embedding/types.hpp"
#include "embedding/vector_codec.hpp"
#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::vector<std::uint8_t> blob(data, data + size);
	const int blob_dimension = static_cast<int>(size / 4);
	fuzz::refuses<embedding::EmbeddingError>([&] {
		const auto vector = embedding::decode_vector(blob, blob_dimension);
		fuzz::require(embedding::encode_vector(vector, blob_dimension) == blob, "a stored vector is written back the same");
	});
	const std::string text = fuzz::bytes_of(data, size);
	const int dimension = text == "[]" ? 0 : static_cast<int>(std::ranges::count(text, ',')) + 1;
	fuzz::refuses<embedding::EmbeddingError>([&] {
		const auto vector = embedding::parse_pgvector_text(text, dimension);
		fuzz::require(embedding::parse_pgvector_text(embedding::pgvector_text(vector, dimension), dimension) == vector, "a vector text reads back the same");
	});
	return 0;
}
