// Domain: persistence-schema
#pragma once
//PostgreSQL の接続プール (portus::DbPool を libpq で実装する)
//  接続先は GENIUS_DATABASE_URL (postgres:// か postgresql:// の URI)。パスワードを含み得るので設定ファイル
//  (genius.config.json、Node 版と共有) には書かず、環境変数か libpq の ~/.pgpass で渡す
#include <memory>
#include <string>

#include <portus/db.hpp>

#include "pg/pool_policy.hpp"

namespace gn::pg {

inline constexpr const char* DATABASE_URL_ENV = "GENIUS_DATABASE_URL";

//url が PostgreSQL の URI でなければ std::invalid_argument
std::unique_ptr<portus::DbPool> make_pool(std::string url, PoolPolicy policy = {});
//GENIUS_DATABASE_URL から作る。無ければ config::ConfigError (黙って SQLite などへ切り替えない)
std::unique_ptr<portus::DbPool> make_pool_from_environment(PoolPolicy policy = {});

}
