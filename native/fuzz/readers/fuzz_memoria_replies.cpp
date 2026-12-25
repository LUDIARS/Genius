// Domain: source-readers
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Memoria の応答。1 行 = 1 回の応答 (日記の一覧・Tabula の mode・メモの一覧・タスクの一覧・見つけた文書の順)
#include "fuzz_support.hpp"
#include "readers/memoria_reader.hpp"
#include "readers/reader_error.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	fuzz::LineReplies replies(fuzz::bytes_of(data, size));
	//時計は 2026-01-15。日記は 1 か月だけ遡る
	readers::MemoriaReader reader("http://127.0.0.1:1", replies.fetch(),
		{ .diary_history_start_month = "2026-01", .now = [] { return std::int64_t{ 1768435200000 }; }, .timeout_ms = {}, .warning_sink = [](const std::string&) {} });
	readers::SourceDocumentBatch batch;
	if (fuzz::refuses<readers::SourceReaderError>([&] { batch = reader.list_documents(std::nullopt); })) return 0;
	for (const auto& descriptor : batch.documents) {
		fuzz::require(descriptor.mtime_ms >= 0 && !descriptor.locator.empty(), "a document has a time and a locator");
		fuzz::refuses<readers::SourceReaderError>([&] { static_cast<void>(reader.read_document(descriptor)); });
	}
	return 0;
}
