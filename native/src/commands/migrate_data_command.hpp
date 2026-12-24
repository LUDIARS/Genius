// Domain: cli-and-eval
#pragma once
//genius migrate-data --from <genius.db>: Node 版の DB の中身を GENIUS_DATABASE_URL の PostgreSQL へ移す (W6)
//  成功: 標準出力に {"database":"postgresql","appliedMigrations":[...],"unfinishedRuns":n,"tables":[{"table":..,"source":n,"target":n},...]}
//        を 1 行、0 を返す (本文と接続先は出さない)
//  失敗: 標準エラーに "Genius data migration failed: <理由>" を 1 行、標準出力には何も出さず 1 を返す。先の DB にデータは残らない
//        (当てたマイグレーションは残る)
#include <ostream>
#include <span>
#include <string>

namespace gn::commands {

int run_migrate_data_command(std::span<const std::string> args, std::ostream& out, std::ostream& err);

}
