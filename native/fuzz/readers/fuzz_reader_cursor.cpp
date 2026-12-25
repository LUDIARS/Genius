// Domain: source-readers
//@spec SPEC-GENIUS-NATIVE-FUZZ
//DB に残した cursor (Node 版が書いたものも読む)
#include "fuzz_support.hpp"
#include "readers/cursor.hpp"
#include "readers/reader_error.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string serialized = fuzz::text_of(data, size);
	fuzz::refuses<readers::SourceReaderError>([&] {
		const auto cursor = readers::parse_reader_cursor("claude-jsonl", serialized);
		fuzz::require(cursor.has_value(), "a stored cursor is read or refused");
		fuzz::require(readers::parse_reader_cursor("claude-jsonl", readers::serialize_reader_cursor(*cursor)) == cursor, "a cursor reads back the same");
	});
	return 0;
}
