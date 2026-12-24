// Domain: cards-store
#include "domain/card_schema.hpp"

#include <cmath>
#include <string>

#include "domain/category_schema.hpp"
#include "domain/discard.hpp"
#include "domain/validation_error.hpp"
#include "text/js_string.hpp"

namespace gn::domain {
namespace {

template <std::size_t N>
std::string one_of(std::string_view value, const std::array<std::string_view, N>& options, std::string_view field) {
	for (const auto option : options) if (value == option) return std::string(value);
	std::string expected;
	for (const auto option : options) expected += (expected.empty() ? "\"" : "|\"") + std::string(option) + "\"";
	throw ValidationError(std::string(field) + ": invalid option: expected one of " + expected);
}

//z.string().trim().min(1).max(max)
std::string bounded_text(std::string_view value, std::size_t max, std::string_view field) {
	std::string trimmed = text::js_trim(value);
	if (trimmed.empty()) throw ValidationError(std::string(field) + " must not be empty");
	if (text::utf16_length(trimmed) > max) {
		throw ValidationError(std::string(field) + " must be at most " + std::to_string(max) + " characters");
	}
	return trimmed;
}

}

std::string parse_domain(std::string_view value) { return one_of(value, CARD_DOMAINS, "domain"); }
std::string parse_visibility(std::string_view value) { return one_of(value, CARD_VISIBILITIES, "visibility"); }
std::string parse_card_change_origin(std::string_view value) { return one_of(value, CARD_CHANGE_ORIGINS, "changedBy"); }
std::string parse_discard_reason(std::string_view value) { return one_of(value, DISCARD_REASONS, "discardReason"); }

std::string parse_card_text(std::string_view value, std::string_view field) { return bounded_text(value, MAX_CARD_TEXT_LENGTH, field); }
std::string parse_card_tag(std::string_view value) { return bounded_text(value, MAX_CARD_TAG_LENGTH, "tag"); }
std::string parse_decision_author(std::string_view value) { return bounded_text(value, MAX_DECISION_AUTHOR_LENGTH, "decidedBy"); }

std::vector<std::string> parse_card_tags(const std::vector<std::string>& tags) {
	if (tags.size() > MAX_CARD_TAG_COUNT) {
		throw ValidationError("tags must contain at most " + std::to_string(MAX_CARD_TAG_COUNT) + " items");
	}
	std::vector<std::string> out;
	out.reserve(tags.size());
	for (const auto& tag : tags) out.push_back(parse_card_tag(tag));
	return out;
}

DistilledCard parse_distilled_card(const DistilledCard& input) {
	DistilledCard card;
	card.domain = parse_domain(input.domain);
	card.visibility = parse_visibility(input.visibility);
	if (input.category) card.category = parse_category_name(*input.category);
	card.situation = parse_card_text(input.situation, "situation");
	card.judgment = parse_card_text(input.judgment, "judgment");
	card.rationale = parse_card_text(input.rationale, "rationale");
	card.tags = parse_card_tags(input.tags);
	if (!std::isfinite(input.confidence) || input.confidence < 0 || input.confidence > 1) {
		throw ValidationError("confidence must be a number between 0 and 1");
	}
	card.confidence = input.confidence;
	return card;
}

}
