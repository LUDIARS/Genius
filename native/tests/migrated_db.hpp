// Domain: persistence-schema
#pragma once
//テスト用の DB: ":memory:" を開き、全マイグレーションを当てる (TS の openDatabase(":memory:") + runMigrations)
#include <lapilli/sqlite.hpp>

#include "db/database.hpp"
#include "db/migrate.hpp"

namespace gn::test {

inline lapilli::sqlite::Database migrated_database() {
	auto database = gn::db::open_database(":memory:");
	gn::db::run_migrations(database);
	return database;
}

}
