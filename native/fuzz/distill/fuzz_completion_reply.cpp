// Domain: distillation
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Ollama の応答。1 行 = 1 回の応答 (tags・chat・chat の順)
#include <stdexcept>

#include "distill/ollama_llm.hpp"
#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	fuzz::LineReplies replies(fuzz::bytes_of(data, size));
	distill::OllamaDistillLlm llm({ .base_url = "http://127.0.0.1:1", .model = "m", .fetch = replies.fetch(), .timeout_ms = {}, .readiness_timeout_ms = {} });
	fuzz::refuses<std::runtime_error>([&] { llm.assert_ready(); });
	fuzz::refuses<std::runtime_error>([&] {
		static_cast<void>(llm.complete({ .purpose = distill::DistillPurpose::cards, .system_prompt = "s", .prompt = std::string("p") }));
	});
	return 0;
}
