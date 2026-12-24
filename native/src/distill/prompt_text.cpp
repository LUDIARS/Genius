// Domain: distillation
#include "distill/prompt_text.hpp"

#include "distill/distill_errors.hpp"

namespace gn::distill {

std::string materialize_prompt(const PromptContent& prompt, std::size_t max_bytes) {
	auto too_large = [&] { return DistillationBackendError("Distillation prompt exceeded " + std::to_string(max_bytes) + " bytes"); };
	if (const auto* text = std::get_if<std::string>(&prompt)) {
		if (text->size() > max_bytes) throw too_large();
		return *text;
	}
	std::string text;
	auto stream = std::get<readers::ContentStreamFactory>(prompt)();
	while (auto chunk = stream->next()) {
		if (chunk->size() > max_bytes - text.size()) throw too_large();
		text += *chunk;
	}
	return text;
}

}
