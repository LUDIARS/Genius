#pragma once
//PostgreSQL 版の全マイグレーション (版の昇順)
//  版の番号は SQLite 版 (src/db/migrations/) と揃える。PostgreSQL 版は SQLite の v13 までを 1 本の基準 (v13) にまとめて始め、
//  v14 以降は両方に同じ番号で足す (W6 で Node 版の SQLite から移し終えたら SQLite 版を止める)
#include <span>

#include "pg/migrations/migration.hpp"

namespace gn::pg {

std::span<const PgMigration> all_pg_migrations();

//v13 の基準 (baseline_v13.cpp)
const PgMigration& baseline_v13();

}
