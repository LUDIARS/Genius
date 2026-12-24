// Domain: distillation
#include "distill/category_vocabulary.hpp"

#include <stdexcept>

#include "text/js_string.hpp"

namespace gn::distill {

std::string render_category_vocabulary(const std::vector<domain::CardCategory>& categories) {
	if (categories.empty()) throw std::invalid_argument("Category vocabulary must not be empty");
	std::string out;
	for (std::size_t i = 0; i < categories.size(); ++i) {
		if (i > 0) out += '\n';
		out += "- `" + categories[i].name + "` — " + categories[i].description;
	}
	return out;
}

std::string render_distill_prompt(std::string_view prompt_template, const std::vector<domain::CardCategory>& categories) {
	if (prompt_template.find(CATEGORY_VOCABULARY_PLACEHOLDER) == std::string_view::npos) {
		throw std::invalid_argument("Distillation prompt template is missing the " + std::string(CATEGORY_VOCABULARY_PLACEHOLDER) + " placeholder");
	}
	//説明は運用者が書く (POST /api/clone/categories)。TS 版が関数の replacer で `$&` などを解釈させないのと同じく、
	//語彙はそのままの文字列として差し込む
	const std::string vocabulary = render_category_vocabulary(categories);
	std::string out;
	std::size_t from = 0;
	for (std::size_t at = prompt_template.find(CATEGORY_VOCABULARY_PLACEHOLDER); at != std::string_view::npos;
		 at = prompt_template.find(CATEGORY_VOCABULARY_PLACEHOLDER, from)) {
		out.append(prompt_template.substr(from, at - from));
		out += vocabulary;
		from = at + CATEGORY_VOCABULARY_PLACEHOLDER.size();
	}
	out.append(prompt_template.substr(from));
	return out;
}

void require_category_names(const std::vector<std::string>& names) {
	if (names.empty()) throw std::invalid_argument("Category vocabulary must not be empty");
	for (const auto& name : names) {
		if (text::js_trim(name).empty()) throw std::invalid_argument("Category vocabulary must not contain empty names");
	}
}

}
