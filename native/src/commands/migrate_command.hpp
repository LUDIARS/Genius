// Domain: cli-and-eval
#pragma once
//genius migrate: 設定の DB にマイグレーションを当てる (src/db/migrate-cli.ts の移植)
//  成功: 標準出力に {"database":"<path>","appliedMigrations":[...]} を 1 行、0 を返す
//  失敗: 標準エラーに "Genius migration failed: <理由>" を 1 行、標準出力には何も出さず 1 を返す
#include <ostream>

#include "config/load_config.hpp"

namespace gn::commands {

int run_migrate_command(const config::LoadConfigOptions& options, std::ostream& out, std::ostream& err);

}
