// Domain: cli-and-eval
#include "commands/pg_migrate_command.hpp"

#include <exception>
#include <string>

#include <portus/json.hpp>

#include "pg/migrate.hpp"
#include "pg/pool.hpp"

namespace gn::commands {

int run_pg_migrate_command(std::ostream& out, std::ostream& err) {
	std::string line;
	try {
		auto pool = pg::make_pool_from_environment({ .capacity = 1 });
		const auto applied = pg::run_pg_migrations(*pool);

		portus::Json versions = portus::Json::array();
		for (const int version : applied) versions.push_back(version);
		line = portus::Json::object({ { "database", "postgresql" }, { "appliedMigrations", std::move(versions) } }).dump();
	} catch (const std::exception& error) {
		err << "Genius migration failed: " << error.what() << "\n";
		return 1;
	}
	out << line << "\n";
	return 0;
}

}
