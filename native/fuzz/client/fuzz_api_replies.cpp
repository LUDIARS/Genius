// Domain: http-api
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Genius 自身の API の応答と、CLI・MCP・評価が受ける入力
#include <stdexcept>

#include "client/contracts.hpp"
#include "fuzz_support.hpp"
#include "json/stringify.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const auto body = fuzz::json_of(fuzz::text_of(data, size));
	if (!body) return 0;
	for (const auto parse : { client::parse_query_input, client::parse_feedback_input }) {
		fuzz::refuses<client::ClientInputError>([&] {
			const json::Value input = parse(*body);
			fuzz::require(json::stringify(parse(input)) == json::stringify(input), "an accepted input is accepted again");
		});
	}
	for (const auto parse : { client::parse_query_batch_result, client::parse_feedback_result, client::parse_ingest_run }) {
		fuzz::refuses<client::ResponseContractError>([&] {
			const json::Value reply = parse(*body);
			fuzz::require(json::stringify(parse(reply)) == json::stringify(reply), "an accepted reply is accepted again");
		});
	}
	fuzz::refuses<client::ResponseContractError>([&] {
		const json::Value result = client::parse_query_result(*body);
		//public でないカードが混ざっていれば std::logic_error (約束どおりの断り方)
		fuzz::refuses<std::logic_error>([&] { static_cast<void>(client::to_public_query_result(result)); });
	});
	return 0;
}
