// Domain: judgment-outcome
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Memoria の行動ログの応答。1 行 = 1 回の応答 (読む順は MemoriaLifelogReader::collect)
#include "fuzz_support.hpp"
#include "outcome/lifelog/memoria_lifelog_reader.hpp"
#include "text/js_string.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	constexpr std::int64_t DAY = 1767225600000;	//2026-01-01T00:00:00Z
	fuzz::LineReplies replies(fuzz::bytes_of(data, size));
	const outcome::MemoriaLifelogReader reader({ .base_url = "http://127.0.0.1:1", .fetch = replies.fetch() });
	fuzz::refuses<outcome::LifelogReadError>([&] {
		for (const auto& event : reader.collect({ .from = DAY, .to = DAY }, DAY).events) {
			fuzz::require(!event.kind.empty() && event.date.size() == 10, "an event has a kind and a date");
			fuzz::require(text::utf16_length(event.text) <= 300, "an event is short");
		}
	});
	return 0;
}
