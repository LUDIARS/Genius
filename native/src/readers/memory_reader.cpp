// Domain: source-readers
#include "readers/memory_reader.hpp"

#include "readers/markdown.hpp"
#include "readers/reader_error.hpp"
#include "text/js_string.hpp"

namespace gn::readers {

MemoryReader::MemoryReader(const std::string& root_directory) : MarkdownDirectoryReader("memory", root_directory) {}

SourceDocument MemoryReader::parse_markdown(const SourceDocumentDescriptor& descriptor, const std::string& markdown) {
	auto parsed = parse_frontmatter(markdown);
	if (text::js_trim(parsed.body).empty()) {
		throw SourceReaderError(source(), "memory body is empty", { .locator = descriptor.locator });
	}
	//frontmatter の title が文字列で空白だけでなければそれ、無ければ本文の最初の見出し
	std::optional<std::string> title;
	if (const auto* configured = parsed.attributes.find("title"); configured != nullptr && configured->is_string() &&
		!text::js_trim(configured->as_string()).empty()) {
		title = text::js_trim(configured->as_string());
	} else {
		title = first_markdown_heading(parsed.body);
	}
	SourceDocument document{ descriptor, source_ref_for(descriptor), std::move(title), parsed.body, json::Value::object() };
	document.metadata.set("frontmatter", std::move(parsed.attributes));
	return document;
}

}
