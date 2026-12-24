// Domain: source-readers
#pragma once
//Markdown のディレクトリを読む Tier 1 リーダの共通部分 (src/readers/markdown-directory-reader.ts)
#include <string>

#include "readers/source_reader.hpp"

namespace gn::readers {

class MarkdownDirectoryReader : public SourceReader {
public:
	const std::string& source() const override { return source_; }
	int tier() const override { return 1; }
	SourceDocumentBatch list_documents(const std::optional<ReaderCursor>& cursor, const ListDocumentsOptions& options = {}) override;
	SourceDocument read_document(const SourceDocumentDescriptor& descriptor) override;

protected:
	//root が空白だけなら std::invalid_argument (TS の TypeError)
	MarkdownDirectoryReader(std::string source, const std::string& root_directory);
	//本文の解釈。形が合わなければ例外 (SourceReaderError 以外は "source document is malformed" に包む)
	virtual SourceDocument parse_markdown(const SourceDocumentDescriptor& descriptor, const std::string& markdown) = 0;
	void assert_descriptor(const SourceDocumentDescriptor& descriptor) const;

	const std::string& root_directory() const { return root_directory_; }

private:
	std::string source_;
	std::string root_directory_;
};

}
