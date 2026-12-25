// Domain: source-readers
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Markdown の frontmatter と見出し (memory・session-logs・channel-archives・review)
#include "fuzz_support.hpp"
#include "json/stringify.hpp"
#include "readers/markdown.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string markdown = fuzz::text_of(data, size);
	fuzz::refuses<readers::FrontmatterError>([&] {
		const auto parsed = readers::parse_frontmatter(markdown);
		fuzz::require(parsed.attributes.is_object(), "the frontmatter is an object");
		fuzz::require(fuzz::json_of(json::stringify(parsed.attributes)).has_value(), "the frontmatter is written as JSON");
	});
	const auto sections = readers::parse_markdown_sections(markdown);
	bool has_heading = false;
	for (const auto& section : sections) {
		fuzz::require(section.heading ? section.level >= 1 && section.level <= 6 : section.level == 0, "a level fits its heading");
		has_heading = has_heading || section.heading.has_value();
	}
	fuzz::require(readers::first_markdown_heading(markdown).has_value() == has_heading, "the first heading is one of the sections");
	fuzz::require(fuzz::json_of(json::stringify(readers::sections_to_json(sections))).has_value(), "the sections are written as JSON");
	return 0;
}
