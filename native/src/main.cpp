//genius の実行ファイル。サブコマンドを振り分ける (src/cli.ts の入口に当たる)
//  migrate (SQLite) と migrate --postgres。query / ingest / serve などは W5 で足す (spec/plan/cpp-port.md の 7 章)
#include <iostream>
#include <string_view>

#include "commands/migrate_command.hpp"
#include "commands/pg_migrate_command.hpp"

namespace {

void print_usage(std::ostream& out) {
	out << "Usage:\n"
		   "  genius migrate              Apply database migrations to the configured data directory (SQLite)\n"
		   "  genius migrate --postgres   Apply database migrations to GENIUS_DATABASE_URL (PostgreSQL)\n"
		   "  genius help                 Show this help\n";
}

}

int main(int argc, char** argv) {
	const std::string_view command = argc > 1 ? argv[1] : "";
	if (command.empty() || command == "help" || command == "--help" || command == "-h") {
		print_usage(std::cout);
		return command.empty() ? 1 : 0;
	}
	if (command == "migrate") {
		if (argc == 3 && std::string_view(argv[2]) == "--postgres") return gn::commands::run_pg_migrate_command(std::cout, std::cerr);
		if (argc > 2) {
			std::cerr << "Genius migration failed: migrate takes no arguments other than --postgres\n";
			return 1;
		}
		return gn::commands::run_migrate_command({}, std::cout, std::cerr);
	}
	std::cerr << "Unknown command: " << command << "\n";
	print_usage(std::cerr);
	return 1;
}
