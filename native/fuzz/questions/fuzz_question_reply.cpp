// Domain: active-questioning
//@spec SPEC-GENIUS-NATIVE-FUZZ
//質問を作る LLM と、回答をカードに整える LLM の答え
#include "distill/schema_issue.hpp"
#include "fuzz_support.hpp"
#include "questions/generated_question_schema.hpp"
#include "questions/shaped_answer_schema.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const auto value = fuzz::json_of(fuzz::text_of(data, size));
	if (!value) return 0;
	fuzz::refuses<distill::SchemaError>([&] {
		fuzz::require(!questions::parse_generated_question_output(*value).question.empty(), "a question is not empty");
	});
	fuzz::refuses<distill::SchemaError>([&] {
		fuzz::require(!questions::parse_shaped_answer(*value).judgment.empty(), "a judgment is not empty");
	});
	return 0;
}
