// Domain: configuration
#pragma once
//要求された取り込み元を設定から引く (src/config/source-resolution.ts の移植)
//  null の取り込み元は、allow_missing なら skipped へ、そうでなければ ConfigError (黙って飛ばさない)
#include <span>
#include <string>

#include "config/types.hpp"

namespace gn::config {

//requested の名前は SOURCE_CONFIG_KEYS の取り込み元名。知らない名前は std::invalid_argument
SourceResolution resolve_configured_sources(const GeniusConfig& config, std::span<const std::string> requested, bool allow_missing);

}
