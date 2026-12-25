// Domain: cli-and-eval
//@spec SPEC-GENIUS-NATIVE-FUZZ
//コマンドラインの引数 (1 行 = 1 つ)
#include <vector>

#include "commands/parse_args.hpp"
#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string input = fuzz::text_of(data, size);
	std::vector<std::string> args;
	for (std::string_view rest = input; !rest.empty();) args.emplace_back(fuzz::take_line(rest));
	for (const bool allow_positionals : { true, false }) {
		fuzz::refuses<commands::UsageError>([&] {
			const auto parsed = commands::parse_args(args, { { "category", true, "c" }, { "limit" }, { "json", false, "j" }, { "help", false, "h" } }, allow_positionals);
			fuzz::require(allow_positionals || parsed.positionals.empty(), "an unwanted positional is refused");
			for (const auto& [name, value] : parsed.values) fuzz::require(name == "category" || name == "limit", "only known options take a value");
			for (const auto& name : parsed.flags) fuzz::require(name == "json" || name == "help", "only known flags are set");
		});
	}
	return 0;
}
