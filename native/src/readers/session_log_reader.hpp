// Domain: source-readers
#pragma once
//source "session-logs" のリーダ (src/readers/session-log-reader.ts)
#include "readers/markdown_directory_reader.hpp"

namespace gn::readers {

class SessionLogReader : public MarkdownDirectoryReader {
public:
	explicit SessionLogReader(const std::string& root_directory);

protected:
	SourceDocument parse_markdown(const SourceDocumentDescriptor& descriptor, const std::string& markdown) override;
};

}
