// Domain: source-readers
#pragma once
//JSONL の会話記録を「[role]\n本文\n」の断片の流れにする (src/readers/jsonl-transcript.ts)
//  全文を持たず、読むたびにファイルの頭から流す (再試行で何度でも最初から流せる)
#include <functional>
#include <optional>
#include <string>

#include "json/value.hpp"
#include "readers/source_reader.hpp"

namespace gn::readers {

//1 記録を断片にする。会話でない記録は std::nullopt
using TranscriptRecordFormatter = std::function<std::optional<std::string>(const json::Value& record)>;

//流している途中の失敗 (壊れた行・オブジェクトでない行・読めない・会話が 1 つも無い) は SourceReaderError
ContentStreamFactory create_replayable_jsonl_transcript(const std::string& source, const std::string& locator,
	const std::string& absolute_path, TranscriptRecordFormatter formatter);

std::optional<std::string> format_claude_transcript_record(const json::Value& record);

std::optional<std::string> format_codex_transcript_record(const json::Value& record);

}
