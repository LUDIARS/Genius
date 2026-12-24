// Domain: native-foundation
#include "clock/now_ms.hpp"

#include <chrono>

namespace gn::clock {

std::int64_t now_ms() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

}
