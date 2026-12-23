//genius の実行ファイル。サブコマンドを振り分ける (src/cli.ts・src/server.ts・src/db/migrate-cli.ts・src/eval/cli.ts の入口に当たる)
//  serve・migrate・eval は起動のしかたと失敗の文面が違うのでここで分け、残りは commands::run_cli に任せる
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "commands/cli.hpp"
#include "commands/eval_command.hpp"
#include "commands/migrate_command.hpp"
#include "commands/pg_migrate_command.hpp"
#include "commands/process_io.hpp"
#include "commands/serve_command.hpp"

namespace {

using Args = std::vector<std::string>;

int run_migrate(const Args& args) {
	if (args.size() == 1 && args[0] == "--postgres") return gn::commands::run_pg_migrate_command(std::cout, std::cerr);
	if (!args.empty()) {
		std::cerr << "Genius migration failed: migrate takes no arguments other than --postgres\n";
		return 1;
	}
	return gn::commands::run_migrate_command({}, std::cout, std::cerr);
}

int run_serve(const Args& args) {
	if (!args.empty()) {
		std::cerr << "[fatal] Genius startup failed: serve takes no arguments\n";
		return 1;
	}
	return gn::commands::run_serve_command({}, std::cerr);
}

//失敗は "<label>: <理由>" を標準エラーに出して 1
template <class Run>
int guarded(const char* label, Run run) {
	try {
		return run();
	} catch (const std::exception& error) {
		std::cerr << label << ": " << error.what() << "\n";
		return 1;
	}
}

}

int main(int argc, char** argv) {
	const gn::commands::Utf8Console console;
	const Args argv_utf8 = gn::commands::utf8_arguments(argc, argv);
	const std::string command = argv_utf8.empty() ? "" : argv_utf8[0];
	const Args rest(argv_utf8.empty() ? argv_utf8.begin() : argv_utf8.begin() + 1, argv_utf8.end());
	if (command == "migrate") return run_migrate(rest);
	if (command == "serve") return run_serve(rest);
	if (command == "eval") return guarded("Genius evaluation failed", [&] { return gn::commands::run_eval_command(rest); });
	return guarded("Genius CLI failed", [&] { return gn::commands::run_cli(argv_utf8); });
}
