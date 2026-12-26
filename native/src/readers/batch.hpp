// Domain: source-readers
#pragma once
//cursor から次に読む文書の並びを決める (src/readers/batch.ts)
//  Tier 1: cursor より新しいものを古い順に全部
//  Tier 2: 新しい順。高水位より新しいもの → 追いつき → 古い backlog の順に、budget の本数まで
#include <optional>
#include <vector>

#include "readers/source_reader.hpp"

namespace gn::readers {

SourceDocumentBatch create_tier_one_batch(const std::string& source, std::vector<SourceDocumentDescriptor> descriptors,
	const std::optional<ReaderCursor>& cursor);

SourceDocumentBatch create_tier_two_batch(const std::string& source, std::vector<SourceDocumentDescriptor> descriptors,
	const std::optional<ReaderCursor>& cursor, std::optional<double> budget_files);

//バッチの途中で読むのをやめたときの cursor。listed は cursor から数えたバッチの documents、processed はその先頭から読み終えた数
//(1 以上、listed の数より小さい)。残りは次の list_documents にまた出る
ReaderCursor cursor_after_part(const std::string& source, int tier, const std::vector<SourceDocumentDescriptor>& listed,
	const std::optional<ReaderCursor>& cursor, std::size_t processed);

}
