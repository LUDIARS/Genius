// Domain: native-foundation
#include "log/exception_type_name.hpp"

#include <cstdlib>
#include <string_view>

#if defined(__GNUC__) || defined(__clang__)
#include <cxxabi.h>
#endif

namespace gn::log {

std::string type_name(const std::type_info& type) {
#if defined(__GNUC__) || defined(__clang__)
	int status = 0;
	char* demangled = abi::__cxa_demangle(type.name(), nullptr, nullptr, &status);
	if (status == 0 && demangled != nullptr) {
		std::string name(demangled);
		std::free(demangled);
		return name;
	}
	std::free(demangled);
	return type.name();
#else
	std::string name(type.name());
	for (const std::string_view prefix : { std::string_view("class "), std::string_view("struct ") }) {
		if (name.starts_with(prefix)) return name.substr(prefix.size());
	}
	return name;
#endif
}

std::string exception_type_name(const std::exception_ptr& error) {
	if (!error) return "unknown";
	try {
		std::rethrow_exception(error);
	} catch (const std::exception& caught) {
		return type_name(typeid(caught));
	} catch (...) {
		return "unknown";
	}
}

}
