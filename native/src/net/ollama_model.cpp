// Domain: native-foundation
#include "net/ollama_model.hpp"

namespace gn::net {
namespace {

std::string_view without_latest_tag(std::string_view model) {
	constexpr std::string_view LATEST = ":latest";
	return model.ends_with(LATEST) ? model.substr(0, model.size() - LATEST.size()) : model;
}

}

bool ollama_models_match(std::string_view left, std::string_view right) {
	return left == right || without_latest_tag(left) == without_latest_tag(right);
}

}
