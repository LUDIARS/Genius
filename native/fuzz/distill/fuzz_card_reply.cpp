// Domain: distillation
//@spec SPEC-GENIUS-NATIVE-FUZZ
//蒸留の LLM が返す文章から取り出す JSON と、そのカード
#include <variant>
#include <vector>

#include "distill/card_output_schema.hpp"
#include "distill/json_completion.hpp"
#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const auto parsed = distill::detail::parse_first_candidate(fuzz::text_of(data, size));
	if (const auto* summary = std::get_if<std::string>(&parsed)) {
		fuzz::require(summary->starts_with("SyntaxError"), "a syntax failure is summarized");
		return 0;
	}
	const json::Value& value = std::get<json::Value>(parsed);
	const std::vector<std::string> categories{ "general", "tech" };
	const auto check = [&](auto validate) {
		try {
			validate();
		} catch (const distill::SchemaError& error) {
			fuzz::require(!error.issues().empty(), "a schema error has an issue");
			static_cast<void>(distill::detail::summarize_schema_error(error));
			static_cast<void>(distill::detail::correction_hint(error));
		}
	};
	check([&] {
		for (const auto& card : distill::parse_card_batch(value, categories)) {
			fuzz::require(card.confidence >= 0 && card.confidence <= 1, "a confidence is 0 to 1");
		}
	});
	check([&] {
		const auto decision = distill::parse_merge_decision(value, categories);
		fuzz::require(decision.merge == decision.card.has_value(), "a merge has a card");
	});
	return 0;
}
