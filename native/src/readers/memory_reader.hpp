// Domain: source-readers
#pragma once
//source "memory" のリーダ (src/readers/memory-reader.ts)
#include "readers/markdown_directory_reader.hpp"

namespace gn::readers {

class MemoryReader : public MarkdownDirectoryReader {
public:
	explicit MemoryReader(const std::string& root_directory);

protected:
	SourceDocument parse_markdown(const SourceDocumentDescriptor& descriptor, const std::string& markdown) override;
};

}
