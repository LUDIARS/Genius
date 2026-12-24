// Domain: distillation
#include "classify/create_classifier.hpp"

#include "classify/text_llm_classifier.hpp"
#include "config/errors.hpp"

namespace gn::classify {

std::unique_ptr<Classifier> create_classifier(const config::LoadedGeniusConfig& config, distill::DistillLlm& llm) {
	if (config.classifier.backend != "distill-llm") {
		throw config::ConfigError("classifier.backend \"" + config.classifier.backend +
			"\" is not available in the C++ build; set classifier.backend to \"distill-llm\"");
	}
	return std::make_unique<TextLlmClassifier>(llm);
}

}
