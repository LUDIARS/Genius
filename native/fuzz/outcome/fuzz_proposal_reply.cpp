// Domain: judgment-outcome
//@spec SPEC-GENIUS-NATIVE-FUZZ
//行動ログから outcome の案を作るローカルの LLM の答え
#include "distill/schema_issue.hpp"
#include "fuzz_support.hpp"
#include "outcome/lifelog/proposal_completion.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	constexpr std::size_t EVENT_COUNT = 3;
	const auto value = fuzz::json_of(fuzz::text_of(data, size));
	if (!value) return 0;
	fuzz::refuses<distill::SchemaError>([&] {
		const auto judgment = outcome::parse_proposal_judgment(*value, EVENT_COUNT, "カードの判断");
		if (!judgment) return;
		fuzz::require(!judgment->evidence.empty(), "a judgment has evidence");
		std::size_t next = 0;
		for (const std::size_t index : judgment->evidence) {
			fuzz::require(index >= next && index < EVENT_COUNT, "the evidence points at the events, in order, once each");
			next = index + 1;
		}
	});
	return 0;
}
