// Domain: cli-and-eval
#include "commands/migrate_data_command.hpp"

#include <chrono>
#include <exception>

#include <portus/json.hpp>

#include "commands/parse_args.hpp"
#include "data_migration/data_migration.hpp"
#include "db/database.hpp"
#include "pg/migrate.hpp"
#include "pg/pool.hpp"

namespace gn::commands {
namespace {

portus::Json run(std::span<const std::string> args) {
	const ParsedArgs parsed = parse_args(args, { { "from" } }, false);
	const auto from = parsed.value("from");
	if (!from || from->empty()) throw UsageError("migrate-data needs --from <genius.db>");

	//元を先に確かめる (元が違えば、先の DB にはマイグレーションも当てない)
	auto source = db::open_database(*from, { .readonly = true, .file_must_exist = true });
	data_migration::require_migratable_source(source);
	auto pool = pg::make_pool_from_environment({ .capacity = 1, .statement_timeout = std::chrono::minutes{ 10 } });
	const auto applied = pg::run_pg_migrations(*pool);
	const auto result = data_migration::migrate_data(source, *pool);

	portus::Json versions = portus::Json::array();
	for (const int version : applied) versions.push_back(version);
	portus::Json tables = portus::Json::array();
	for (const auto& table : result.tables) {
		tables.push_back(portus::Json::object({ { "table", table.table }, { "source", table.source_rows }, { "target", table.target_rows } }));
	}
	return portus::Json::object({ { "database", "postgresql" }, { "appliedMigrations", std::move(versions) },
		{ "unfinishedRuns", result.unfinished_runs }, { "tables", std::move(tables) } });
}

}

int run_migrate_data_command(std::span<const std::string> args, std::ostream& out, std::ostream& err) {
	std::string line;
	try {
		line = run(args).dump();
	} catch (const std::exception& error) {
		err << "Genius data migration failed: " << error.what() << "\n";
		return 1;
	}
	out << line << "\n";
	return 0;
}

}
