// Domain: source-readers
#include "readers/markdown_directory_reader.hpp"

#include <stdexcept>

#include "readers/batch.hpp"
#include "readers/file_tree.hpp"
#include "readers/reader_error.hpp"
#include "readers/text_file.hpp"
#include "text/js_string.hpp"

namespace gn::readers {
MarkdownDirectoryReader::MarkdownDirectoryReader(std::string source, const std::string& root_directory)
	: source_(std::move(source)) {
	if (text::js_trim(root_directory).empty()) throw std::invalid_argument("rootDirectory must be a non-empty path");
	root_directory_ = resolve_root(root_directory);
}

SourceDocumentBatch MarkdownDirectoryReader::list_documents(const std::optional<ReaderCursor>& cursor, const ListDocumentsOptions&) {
	const auto files = list_files_recursively(source_, root_directory_, [](const std::string& locator) { return lowercase_ends_with(locator, ".md"); });
	std::vector<SourceDocumentDescriptor> descriptors;
	for (const auto& file : files) {
		descriptors.push_back({ source_, tier(), file.locator, file.mtime_ms, file.size_bytes, std::nullopt });
	}
	return create_tier_one_batch(source_, std::move(descriptors), cursor);
}

SourceDocument MarkdownDirectoryReader::read_document(const SourceDocumentDescriptor& descriptor) {
	assert_descriptor(descriptor);
	const auto absolute_path = resolve_source_file(source_, root_directory_, descriptor.locator);
	std::error_code error;
	const auto markdown = read_text_file(absolute_path, error);
	if (!markdown) {
		throw SourceReaderError(source_, "cannot read source document", { .locator = descriptor.locator, .cause = error });
	}
	if (text::js_trim(*markdown).empty()) {
		throw SourceReaderError(source_, "source document is empty", { .locator = descriptor.locator });
	}
	try {
		return parse_markdown(descriptor, *markdown);
	} catch (const SourceReaderError&) {
		throw;
	} catch (const std::exception& cause) {
		throw SourceReaderError(source_, "source document is malformed", { .locator = descriptor.locator, .cause_message = cause.what() });
	}
}

void MarkdownDirectoryReader::assert_descriptor(const SourceDocumentDescriptor& descriptor) const {
	if (descriptor.source != source_ || descriptor.tier != tier()) {
		throw SourceReaderError(source_, "descriptor belongs to another reader", { .locator = descriptor.locator });
	}
}

}
