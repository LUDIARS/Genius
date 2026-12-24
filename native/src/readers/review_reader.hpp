// Domain: source-readers
#pragma once
//source "review" のリーダ (src/readers/review-reader.ts)
//  プロジェクトごとの latest.json が指す日付ディレクトリの Markdown を文書にし、latest.json の中身を頭に付ける
#include <string>
#include <vector>

#include "json/value.hpp"
#include "readers/file_tree.hpp"
#include "readers/source_reader.hpp"

namespace gn::readers {

class ReviewReader : public SourceReader {
public:
	explicit ReviewReader(const std::string& root_directory);

	const std::string& source() const override { return source_; }
	int tier() const override { return 1; }
	SourceDocumentBatch list_documents(const std::optional<ReaderCursor>& cursor, const ListDocumentsOptions& options = {}) override;
	SourceDocument read_document(const SourceDocumentDescriptor& descriptor) override;

private:
	struct Manifest {
		std::string date;
		json::Value raw;
	};

	std::vector<FileEntry> list_latest_markdown(const std::string& directory) const;
	Manifest read_manifest(const std::string& locator) const;
	void assert_descriptor(const SourceDocumentDescriptor& descriptor) const;

	std::string source_ = "review";
	std::string root_directory_;
};

}
