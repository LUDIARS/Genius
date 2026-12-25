// Domain: configuration
//@spec SPEC-GENIUS-NATIVE-FUZZ
//genius.config.json の中身
#include <portus/json.hpp>

#include "config/config_schema.hpp"
#include "config/errors.hpp"
#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string text = fuzz::bytes_of(data, size);
	portus::Json decoded;
	if (fuzz::refuses<portus::JsonError>([&] { decoded = portus::Json::parse(text); })) return 0;
	if (!decoded.is_object()) return 0;	//load_config がここまでに断る
	fuzz::refuses<config::ConfigError>([&] { static_cast<void>(config::parse_config(decoded, "genius.config.json")); });
	return 0;
}
