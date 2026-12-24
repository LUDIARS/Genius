// Domain: configuration
#pragma once
//このプロセスが名乗る版 (AIFormat RULE_SRE §2.3)
#include <string>

#include "config/environment.hpp"

namespace gn::config {

//Excubitor が起動時に渡した値 → GENIUS_SERVICE_VERSION。どちらも無いか空白だけなら "unknown" (古い版を名乗り続けないよう、ソースに版を書かない)
std::string resolve_service_version(const EnvironmentLookup& environment);

}
