// Domain: elegantia-route
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Elegantia の登録の応答
#include "elegantia/elegantia_client.hpp"
#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	elegantia::ElegantiaClient client({ .base_url = "http://127.0.0.1:1", .timeout_ms = 1000, .fetch = fuzz::reply_with(fuzz::bytes_of(data, size)) });
	fuzz::refuses<elegantia::ElegantiaRequestError>([&] {
		const auto registration = client.register_antipattern(
			{ .source_ref = "genius:card:c1", .title = "t", .summary = "s", .detect = {}, .fix = "f", .tags = {} });
		fuzz::require(!registration.id.empty(), "a registration has an id");
	});
	return 0;
}
