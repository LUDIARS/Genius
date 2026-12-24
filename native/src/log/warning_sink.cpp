// Domain: native-foundation
#include "log/warning_sink.hpp"

#include <cstdio>

namespace gn::log {

WarningSink stderr_warning_sink() {
	return [](const std::string& message) {
		const std::string line = message + "\n";
		std::fwrite(line.data(), 1, line.size(), stderr);
		std::fflush(stderr);
	};
}

}
