// Domain: cards-store
#include "domain/category_schema.hpp"

#include "domain/category.hpp"
#include "domain/validation_error.hpp"
#include "text/js_string.hpp"

namespace gn::domain {
namespace {

std::string bounded(std::string_view value, std::size_t max, const char* field) {
	std::string trimmed = text::js_trim(value);
	if (trimmed.empty()) throw ValidationError(std::string(field) + " must not be empty");
	if (text::utf16_length(trimmed) > max) {
		throw ValidationError(std::string(field) + " must be at most " + std::to_string(max) + " characters");
	}
	return trimmed;
}

}

std::string parse_category_name(std::string_view value) { return bounded(value, MAX_CATEGORY_NAME_LENGTH, "category"); }
std::string parse_category_description(std::string_view value) { return bounded(value, MAX_CATEGORY_DESCRIPTION_LENGTH, "description"); }

}
