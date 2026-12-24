// Domain: persistence-schema
#pragma once
//PostgreSQL 版のマイグレーションを順に当てる (SQLite 版 src/db/migrate.hpp と同じ約束)
//  - schema_migrations に当てた版を記録し、当て済みの版は飛ばす (何度呼んでもよい)
//  - 1 本ずつトランザクションで当てる (PostgreSQL は DDL もトランザクションに入る)。失敗した 1 本は戻り、それ以前は残る
//  - 各トランザクションの頭で pg_advisory_xact_lock を取り、同時に走った別のプロセスと二重に当てない
//  - 当てる前にサーバーが PostgreSQL 16 以上であることを確かめる (`IS JSON ARRAY` を使うため)
#include <span>
#include <vector>

#include <portus/db.hpp>

#include "clock/now_ms.hpp"
#include "pg/migrations/migrations.hpp"

namespace gn::pg {

//他の用途の advisory lock と重ならない固定の鍵 ("Genius" + 1)
inline constexpr long long MIGRATION_LOCK_KEY = 0x47656E6975730001LL;
inline constexpr int MINIMUM_SERVER_VERSION = 160000;

//今回当てた版を昇順で返す。版が正の整数の狭義の昇順でなければ std::invalid_argument (何も当てない)。
//サーバーが古ければ std::runtime_error (何も当てない)
std::vector<int> run_pg_migrations(portus::DbPool& pool, std::span<const PgMigration> migrations = all_pg_migrations(),
	const clock::Clock& now = clock::now_ms);

}
