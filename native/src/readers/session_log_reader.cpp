// Domain: source-readers
#include "readers/session_log_reader.hpp"

#include "readers/markdown.hpp"

namespace gn::readers {

SessionLogReader::SessionLogReader(const std::string& root_directory) : MarkdownDirectoryReader("session-logs", root_directory) {}

SourceDocument SessionLogReader::parse_markdown(const SourceDocumentDescriptor& descriptor, const std::string& markdown) {
	const auto sections = parse_markdown_sections(markdown);
	std::optional<std::string> title;
	for (const auto& section : sections) {
		if (section.heading) {
			title = section.heading;
			break;
		}
	}
	SourceDocument document{ descriptor, source_ref_for(descriptor), std::move(title), markdown, json::Value::object() };
	document.metadata.set("sections", sections_to_json(sections));
	return document;
}

}
