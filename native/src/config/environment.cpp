// Domain: configuration
//@spec 環境変数 override
#include "config/environment.hpp"

#include <cstdlib>
#include <utility>

#ifdef _WIN32
#include "text/malloc_text.hpp"
#endif

namespace gn::config {
namespace {

std::optional<std::string> read_process_variable(const std::string& name) {
#ifdef _WIN32
	//UCRT は getenv を非推奨にしている (C4996)。_dupenv_s は呼び出し側が free する
	char* value = nullptr;
	std::size_t length = 0;
	if (_dupenv_s(&value, &length, name.c_str()) != 0 || value == nullptr) return std::nullopt;
	const text::MallocText owned(value);
	return std::string(value);
#else
	const char* value = std::getenv(name.c_str());
	if (value == nullptr) return std::nullopt;
	return std::string(value);
#endif
}

}

EnvironmentLookup process_environment() {
	return [](const std::string& name) { return read_process_variable(name); };
}

void forget_environment_variable(const char* name) {
#ifdef _WIN32
	(void)_putenv_s(name, "");
#else
	(void)unsetenv(name);
#endif
}

EnvironmentLookup fixed_environment(std::map<std::string, std::string> values) {
	return [values = std::move(values)](const std::string& name) -> std::optional<std::string> {
		const auto found = values.find(name);
		if (found == values.end()) return std::nullopt;
		return found->second;
	};
}

}
