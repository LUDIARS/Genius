// Domain: embedding
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Ollama の埋め込みの応答。1 行 = 1 回の応答 (tags・embed・embed の順)
#include <array>

#include "embedding/ollama_client.hpp"
#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	fuzz::LineReplies replies(fuzz::bytes_of(data, size));
	embedding::OllamaEmbeddingClient client(
		{ .base_url = "http://127.0.0.1:1", .model = "m", .dimension = 2, .fetch = replies.fetch(), .timeout_ms = {}, .num_gpu = {}, .keep_alive = {} });
	fuzz::refuses<embedding::EmbeddingError>([&] { client.assert_ready(); });
	fuzz::refuses<embedding::EmbeddingError>([&] {
		const std::array<std::string, 2> texts{ "a", "b" };
		const auto vectors = client.embed(texts);
		fuzz::require(vectors.size() == 2 && vectors[0].size() == 2 && vectors[1].size() == 2, "every text has a vector of the dimension");
	});
	return 0;
}
