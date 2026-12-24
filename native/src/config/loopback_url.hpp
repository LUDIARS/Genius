// Domain: configuration
#pragma once
//loopback (127.0.0.1 / localhost / [::1]) を指す http(s) URL だけを受ける (src/config/loopback-url.ts の移植)
//埋め込み・Memoria・Concordia など、このマシンの外へ出してはいけない送り先の検査に使う
#include <string>
#include <string_view>

#include "config/http_url.hpp"

namespace gn::config {

//loopback でない・資格情報付き・クエリやフラグメント付きは ConfigError
HttpUrl assert_loopback_http_url(std::string_view value, std::string_view label);

//要求ヘッダ用の述語版。不正な値は「loopback でない」として false (拒否は呼び出し側が明示する)
bool is_loopback_origin(std::string_view value);

//検査して、末尾の "/" を 1 つ落とした形で返す (Node 版の url.toString().replace(/\/$/, ""))
std::string normalize_loopback_http_url(std::string_view value, std::string_view label);

}
