// Domain: source-readers
#pragma once
//JSONL の transcript を読む Tier 2 リーダ (src/readers/tier-two-jsonl-reader.ts)
#include <optional>
#include <string>

#include "readers/claude_session_origin.hpp"
#include "readers/jsonl_transcript.hpp"
#include "readers/source_reader.hpp"

namespace gn::readers {

class TierTwoJsonlReader : public SourceReader {
public:
	//source は "claude-jsonl" か "codex-jsonl"。session_probe が空 = この形式には構造的な手掛かりが無い (codex)。
	//文書は「元のセッション不明」として扱われる
	TierTwoJsonlReader(std::string source, const std::string& root_directory, TranscriptRecordFormatter formatter,
		ConcordiaSessionProbe session_probe = {});

	const std::string& source() const override { return source_; }
	int tier() const override { return 2; }
	SourceDocumentBatch list_documents(const std::optional<ReaderCursor>& cursor, const ListDocumentsOptions& options = {}) override;
	SourceDocument read_document(const SourceDocumentDescriptor& descriptor) override;

	//source から見た locator の transcript が属する Concordia session id (spec/feature/operations.md §14)。
	//特定できなければ std::nullopt。質問の元セッションをカードの sourceRef から辿るときに使う
	std::optional<std::string> concordia_session_id_for(const std::string& locator);

private:
	std::optional<std::string> probe(const std::string& absolute_path, const std::string& locator);
	void assert_descriptor(const SourceDocumentDescriptor& descriptor) const;

	std::string source_;
	std::string root_directory_;
	TranscriptRecordFormatter formatter_;
	ConcordiaSessionProbe session_probe_;
};

}
