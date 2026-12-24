// Domain: http-api
#pragma once
//Genius 自身の HTTP API の接続先 (src/client/base-url.ts の移植)。CLI・評価・MCP が使う。loopback の http だけを受ける
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "config/environment.hpp"

namespace gn::client {

class BaseUrlError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

//"http://host[:port]" に整える。http でない・loopback でない・資格情報やパス付きは BaseUrlError
std::string normalize_loopback_base_url(std::string_view value);

//GENIUS_BASE_URL → GENIUS_PORT → 設定の port の順。どれも無ければ BaseUrlError (既定値で繋がない)
std::string resolve_genius_base_url(const config::EnvironmentLookup& environment, std::optional<int> configured_port = std::nullopt);

}
