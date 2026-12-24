// Domain: cli-and-eval
#pragma once
//genius migrate --postgres: GENIUS_DATABASE_URL の PostgreSQL にマイグレーションを当てる
//  成功: 標準出力に {"database":"postgresql","appliedMigrations":[...]} を 1 行、0 を返す (URL はパスワードを含み得るので出さない)
//  失敗: 標準エラーに "Genius migration failed: <理由>" を 1 行、標準出力には何も出さず 1 を返す
//  W6 で Node 版のデータを移すまでは、既定の `genius migrate` は SQLite のまま (Node 版と同じ DB を扱う)
#include <ostream>

namespace gn::commands {

int run_pg_migrate_command(std::ostream& out, std::ostream& err);

}
