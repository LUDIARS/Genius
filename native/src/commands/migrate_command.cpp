// Domain: cli-and-eval
#include "commands/migrate_command.hpp"

#include <exception>
#include <string>

#include <portus/json.hpp>

#include "db/database.hpp"
#include "db/migrate.hpp"

namespace gn::commands {

int run_migrate_command(const config::LoadConfigOptions& options, std::ostream& out, std::ostream& err) {
	std::string line;
	try {
		const auto loaded = config::load_config(options);
		const std::string filename = db::database_filename(loaded.data_dir);
		auto database = db::open_database(filename);
		const auto applied = db::run_migrations(database);

		portus::Json versions = portus::Json::array();
		for (const int version : applied) versions.push_back(version);
		line = portus::Json::object({ { "database", filename }, { "appliedMigrations", std::move(versions) } }).dump();
	} catch (const std::exception& error) {
		//理由を添えて非 0 で終わる (黙って成功扱いにしない)。途中まで当てた版は DB に残る (1 本ずつ commit)
		err << "Genius migration failed: " << error.what() << "\n";
		return 1;
	}
	out << line << "\n";
	return 0;
}

}
