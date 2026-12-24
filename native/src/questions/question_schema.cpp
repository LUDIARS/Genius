// Domain: active-questioning
#include "questions/question_schema.hpp"

#include <algorithm>
#include <set>

#include "domain/card_schema.hpp"
#include "domain/category_schema.hpp"
#include "domain/validation_error.hpp"
#include "text/js_string.hpp"

namespace gn::questions {
namespace {

template <std::size_t N>
std::string one_of(std::string_view value, const std::array<std::string_view, N>& options, std::string_view field) {
	if (std::ranges::find(options, value) != options.end()) return std::string(value);
	throw domain::ValidationError(std::string(field) + ": invalid option: " + std::string(value));
}

std::string bounded_text(std::string_view value, std::size_t max, std::string_view field) {
	std::string trimmed = text::js_trim(value);
	if (trimmed.empty()) throw domain::ValidationError(std::string(field) + " must not be empty");
	if (text::utf16_length(trimmed) > max) throw domain::ValidationError(std::string(field) + " must be at most " + std::to_string(max) + " characters");
	return trimmed;
}

}

QuestionTarget parse_question_target(const QuestionTarget& target) {
	return QuestionTarget{
		.kind = one_of(target.kind, QUESTION_TARGET_KINDS, "target kind"),
		.id = bounded_text(target.id, MAX_QUESTION_TARGET_ID_LENGTH, "target id"),
	};
}

GeneratedQuestion parse_generated_question(const GeneratedQuestion& input) {
	if (input.targets.empty()) throw domain::ValidationError("Question must have at least one target");
	GeneratedQuestion out;
	std::set<std::pair<std::string, std::string>> seen;
	for (const auto& target : input.targets) {
		auto parsed = parse_question_target(target);
		seen.emplace(parsed.kind, parsed.id);
		out.targets.push_back(std::move(parsed));
	}
	if (seen.size() != out.targets.size()) throw domain::ValidationError("Question targets must be unique within a question");
	out.question = bounded_text(input.question, MAX_QUESTION_TEXT_LENGTH, "question");
	out.context = bounded_text(input.context, MAX_QUESTION_TEXT_LENGTH, "context");
	out.category = domain::parse_category_name(input.category);
	out.domain = domain::parse_domain(input.domain);
	out.visibility = domain::parse_visibility(input.visibility);
	out.gap_kind = one_of(input.gap_kind, GAP_KINDS, "gapKind");
	return out;
}

bool is_dedupe_target_kind(std::string_view kind) { return std::ranges::find(DEDUPE_TARGET_KINDS, kind) != DEDUPE_TARGET_KINDS.end(); }

}
