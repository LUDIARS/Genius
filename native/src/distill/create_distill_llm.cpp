// Domain: distillation
#include "distill/create_distill_llm.hpp"

#include "distill/claude_cli_llm.hpp"
#include "distill/ollama_llm.hpp"

namespace gn::distill {

std::unique_ptr<DistillLlm> create_distill_llm(const config::LoadedGeniusConfig& config) {
	if (config.distill.backend == "ollama") {
		OllamaDistillLlmOptions options;
		options.base_url = config.embedding.base_url;
		options.model = config.distill.ollama_model;
		return std::make_unique<OllamaDistillLlm>(std::move(options));
	}
	ClaudeCliLlmOptions options;
	options.model = config.distill.model;
	options.sensitive_check_model = config.distill.sensitive_check_model;
	return std::make_unique<ClaudeCliDistillLlm>(std::move(options));
}

}
