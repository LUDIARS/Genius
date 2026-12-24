// Domain: persistence-schema
#pragma once
//マイグレーションを順に当てる (src/db/migrate.ts の移植)
//  - schema_migrations に当てた版を記録し、当て済みの版は飛ばす (何度呼んでもよい)
//  - 1 本ずつトランザクションで当てる。途中で失敗したらその 1 本は戻り、それ以前に当てたものは残る
//  - rebuilds_referenced_table のものは外部キー検査を止めて当て、commit 前に foreign_key_check で確かめる
#include <span>
#include <vector>

#include <lapilli/sqlite.hpp>

#include "db/migrations/migration.hpp"

namespace gn::db {

//Genius の全マイグレーション (版の昇順)。src/db/migrations/index.ts の MIGRATIONS
std::span<const Migration> all_migrations();

//今回当てた版を昇順で返す。版が正の整数の狭義の昇順でなければ std::invalid_argument (何も当てない)
std::vector<int> run_migrations(lapilli::sqlite::Database& database, std::span<const Migration> migrations = all_migrations());

}
