// Domain: configuration
//@spec 設定 — genius.config.json
#pragma once
//設定の不備 (src/config/errors.ts の ConfigError)。起動時に落とすための例外で、握りつぶして既定値に戻さない
#include <stdexcept>
#include <string>

namespace gn::config {

class ConfigError : public std::runtime_error {
public:
	explicit ConfigError(const std::string& message) : std::runtime_error(message) {}
};

}
