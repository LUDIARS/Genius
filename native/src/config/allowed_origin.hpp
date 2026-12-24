// Domain: configuration
#pragma once
//server.allowedOrigins の 1 項目を検査し、ブラウザが Origin ヘッダに載せる形 (scheme://host[:port]) で返す
//(src/config/allowed-origin.ts の移植)。認証の無いサービスの入口なので、資格情報・パス・クエリなど
//「違う値を同じに見せうるもの」は正規化で消さずに ConfigError で断る
//@implements SPEC-GENIUS-HTTP-ORIGIN-BOUNDARY
#include <string>
#include <string_view>

namespace gn::config {

std::string normalize_allowed_origin(std::string_view value, std::string_view label);

}
