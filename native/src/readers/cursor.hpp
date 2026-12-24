// Domain: source-readers
#pragma once
//リーダの cursor の比較・検査・JSON (src/readers/cursor.ts)。DB の cursor を Node 版と同じ JSON で読み書きする
#include <optional>
#include <string>

#include "readers/source_reader.hpp"

namespace gn::readers {

//mtimeMs、同じなら locator (JS の文字列の < = UTF-16 の順) で比べる
int compare_cursor_positions(const CursorPosition& left, const CursorPosition& right);

CursorPosition position_from_descriptor(const SourceDocumentDescriptor& descriptor);

ReaderCursor cursor_from_position(const CursorPosition& position);

//JSON.stringify(cursor) と同じ綴り (mtimeMs, locator, backfill, catchUp の順)。不正なら std::invalid_argument
std::string serialize_reader_cursor(const ReaderCursor& cursor);

//null (std::nullopt) はそのまま。不正なら SourceReaderError
std::optional<ReaderCursor> parse_reader_cursor(const std::string& source, const std::optional<std::string>& serialized);

void assert_cursor_for_source(const std::string& source, const std::optional<ReaderCursor>& cursor);

}
