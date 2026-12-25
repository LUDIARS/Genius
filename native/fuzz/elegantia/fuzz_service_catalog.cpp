// Domain: elegantia-route
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Excubitor の catalog。1 行目は探す service の code、残りは catalog
#include "config/errors.hpp"
#include "elegantia/catalog_port.hpp"
#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string input = fuzz::bytes_of(data, size);
	std::string_view rest = input;
	const std::string_view code = fuzz::take_line(rest);
	fuzz::refuses<config::ConfigError>([&] {
		const int port = elegantia::catalog_service_port(rest, code);
		fuzz::require(port >= 1 && port <= 65535, "the port is in range");
	});
	return 0;
}
