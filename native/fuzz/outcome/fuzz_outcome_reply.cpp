// Domain: judgment-outcome
//@spec SPEC-GENIUS-NATIVE-FUZZ
//「結果は?」への人の返信
#include "fuzz_support.hpp"
#include "outcome/outcome_reply.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const auto reply = outcome::parse_outcome_reply(fuzz::text_of(data, size), "カードの判断");
	if (!reply) {
		fuzz::require(!reply.error().empty(), "a refused reply says why");
		return 0;
	}
	fuzz::require(reply->verdict == "match" || reply->verdict == "mismatch", "the verdict is match or mismatch");
	fuzz::require(!reply->adopted_decision.empty(), "the adopted decision is not empty");
	return 0;
}
