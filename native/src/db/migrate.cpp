// Domain: persistence-schema
#include "db/migrate.hpp"

#include <concepts>
#include <set>
#include <stdexcept>
#include <string>

#include "db/migrations/migration_support.hpp"
#include "db/migrations/migrations.hpp"

namespace gn::db {

namespace {

using lapilli::sqlite::Database;
using lapilli::sqlite::Statement;

void create_migration_table(Database& database) {
	database.exec(R"SQL(
    CREATE TABLE IF NOT EXISTS schema_migrations (
      version INTEGER PRIMARY KEY,
      name TEXT NOT NULL,
      applied_at INTEGER NOT NULL
    )
  )SQL");
}

void assert_migration_sequence(std::span<const Migration> migrations) {
	int previous = 0;
	for (const auto& migration : migrations) {
		if (migration.version <= previous || migration.up == nullptr) {
			throw std::invalid_argument("Migrations must have strictly increasing positive integer versions");
		}
		previous = migration.version;
	}
}

bool foreign_keys_enabled(Database& database) {
	auto statement = database.prepare("PRAGMA foreign_keys");
	return statement.first([](const Statement& row) { return row.column_int64(0); }).value_or(0) == 1;
}

//foreign_keys を止めて body を動かし、どの経路でも元に戻す (Node 版の withForeignKeysSuspended)
template <std::invocable F>
void with_foreign_keys_suspended(Database& database, F&& body) {
	const bool was_enabled = foreign_keys_enabled(database);
	if (!was_enabled) {
		body();
		return;
	}
	database.exec("PRAGMA foreign_keys = OFF");
	try {
		body();
	} catch (...) {
		database.exec("PRAGMA foreign_keys = ON");
		throw;
	}
	database.exec("PRAGMA foreign_keys = ON");
}

//作り直しの間は外部キー検査が止まっていたので、commit 前に明示的に確かめる (Node 版の assertForeignKeysIntact)
void assert_foreign_keys_intact(Database& database, const Migration& migration) {
	std::size_t violations = 0;
	database.prepare("PRAGMA foreign_key_check").for_each([&](const Statement&) { ++violations; });
	if (violations > 0) {
		throw std::runtime_error("Migration " + std::to_string(migration.version) + " left " + std::to_string(violations) +
			" foreign key violation(s)");
	}
}

void apply(Database& database, const Migration& migration, Statement& record) {
	//better-sqlite3 の transaction() と同じ DEFERRED (書き込みに上がる時点でロックを取る)
	lapilli::sqlite::Transaction transaction(database, lapilli::sqlite::TransactionMode::deferred);
	migration.up(database);
	if (migration.rebuilds_referenced_table) assert_foreign_keys_intact(database, migration);
	record.bind_all(static_cast<std::int64_t>(migration.version), migration.name, migrations::now_ms()).run();
	transaction.commit();
}

}

std::span<const Migration> all_migrations() {
	return migrations::all();
}

std::vector<int> run_migrations(Database& database, std::span<const Migration> migrations) {
	assert_migration_sequence(migrations);
	create_migration_table(database);

	std::set<std::int64_t> applied;
	database.prepare("SELECT version FROM schema_migrations").for_each([&](const Statement& row) {
		applied.insert(row.column_int64(0));
	});
	auto record = database.prepare("INSERT INTO schema_migrations(version, name, applied_at) VALUES (?, ?, ?)");

	std::vector<int> newly_applied;
	for (const auto& migration : migrations) {
		if (applied.contains(migration.version)) continue;
		if (migration.rebuilds_referenced_table) {
			with_foreign_keys_suspended(database, [&] { apply(database, migration, record); });
		} else {
			apply(database, migration, record);
		}
		newly_applied.push_back(migration.version);
	}
	return newly_applied;
}

}
