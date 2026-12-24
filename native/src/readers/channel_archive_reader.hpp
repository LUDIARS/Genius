// Domain: source-readers
#pragma once
//source "channel-archives" のリーダ (src/readers/channel-archive-reader.ts)
#include "readers/markdown_directory_reader.hpp"

namespace gn::readers {

class ChannelArchiveReader : public MarkdownDirectoryReader {
public:
	explicit ChannelArchiveReader(const std::string& root_directory);

protected:
	SourceDocument parse_markdown(const SourceDocumentDescriptor& descriptor, const std::string& markdown) override;
};

}
