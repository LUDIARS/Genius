// Domain: native-foundation
//@spec 2.2 移行後 (C++)
#include "net/fetch.hpp"

#include <climits>

namespace gn::net {

Fetch or_default(Fetch fetch) {
	return fetch ? std::move(fetch) : Fetch(&portus::fetch);
}

int clamp_timeout_ms(long long timeout_ms) {
	return timeout_ms > INT_MAX ? INT_MAX : static_cast<int>(timeout_ms);
}

}
