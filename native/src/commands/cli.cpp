// Domain: cli-and-eval
#include "commands/cli.hpp"

#include <iostream>
#include <span>
#include <string_view>
#include <utility>

#include "client/base_url.hpp"
#include "commands/cli_commands.hpp"
#include "commands/parse_args.hpp"
#include "distill/create_distill_llm.hpp"
#include "pg/pool.hpp"

namespace gn::commands {
namespace {

//1 本を持ったまま判定を待つコマンドが、途中の保存でもう 1 本借りる
constexpr std::size_t CLI_POOL_CAPACITY = 4;

using Command = int (*)(Args args, const CliContext& context);

Command find_command(std::string_view name) {
	static constexpr std::pair<std::string_view, Command> COMMANDS[] = {
		{ "query", run_query_command },
		{ "ingest", run_ingest_command },
		{ "stats", run_stats_command },
		{ "reembed", run_reembed_command },
		{ "categorize", run_categorize_command },
		{ "feedback", run_feedback_command },
		{ "outcome", run_outcome_command },
		{ "seats", run_seats_command },
	};
	for (const auto& [command, run] : COMMANDS) {
		if (command == name) return run;
	}
	return nullptr;
}

}

std::string cli_usage() {
	return "Usage:\n"
		   "  genius serve                Run the HTTP API and the ingest pipeline (PostgreSQL)\n"
		   "  genius mcp                  Run the MCP stdio server against the running Genius API\n"
		   "  genius migrate              Apply database migrations to the configured data directory (SQLite)\n"
		   "  genius migrate --postgres   Apply database migrations to GENIUS_DATABASE_URL (PostgreSQL)\n"
		   "  genius migrate-data --from <genius.db>   Copy a Node version database into an empty GENIUS_DATABASE_URL (PostgreSQL)\n"
		   "  genius query \"<text>\" [--domain work|hobby] [--visibility public|sensitive] [--categories a,b] [-k 8]\n"
		   "  genius ingest [--sources memory,review] [--tier2 [--budget-files 500]] [--allow-missing] [--retry-failed]\n"
		   "  genius stats\n"
		   "  genius reembed --model <name>\n"
		   "  genius categorize --missing   # backfill categories for cards without one\n"
		   "  genius feedback <cardId> <great|good|poor|not-in-case> [--note <text>] [--source <name>] [--query-id <id>]\n"
		   "  genius outcome set <cardId> --verdict match|mismatch --adopted <text> --result <text> --by <id>\n"
		   "  genius outcome get <cardId>\n"
		   "  genius outcome stats [--seat <seat>] [--from <iso|ms>] [--to <iso|ms>]\n"
		   "  genius outcome followup   # post due \"結果は?\" follow-ups and ingest replies once\n"
		   "  genius outcome propose [--card <id> | --limit <n>]   # draft outcomes from the activity log (local only)\n"
		   "  genius outcome proposals [--status proposed|confirmed|rejected] [--limit 50] [--offset 0]\n"
		   "  genius outcome confirm|reject <cardId> --by <id>\n"
		   "  genius outcome correct <cardId> --verdict match|mismatch --adopted <text> --result <text> --by <id>\n"
		   "  genius seats propose [--limit 100]   # classify unseated cards into proposals\n"
		   "  genius seats list [--status proposed|confirmed|rejected] [--limit 50] [--offset 0]\n"
		   "  genius seats confirm <cardId> [--seat <seat>|none] --by <id>\n"
		   "  genius seats reject <cardId> --by <id>\n"
		   "  genius eval [--gold eval/gold.jsonl]   # recall@8 against the running server\n";
}

int run_cli(const std::vector<std::string>& argv, CliDependencies dependencies) {
	const auto write_stdout = dependencies.write_stdout ? std::move(dependencies.write_stdout) : [](const std::string& text) { std::cout << text << std::flush; };
	const std::string name = argv.empty() ? "" : argv[0];
	if (name.empty() || name == "help" || name == "--help" || name == "-h") {
		write_stdout(cli_usage());
		return name.empty() ? 1 : 0;
	}
	if (!dependencies.config.environment) dependencies.config.environment = config::process_environment();
	const config::LoadedGeniusConfig config = config::load_config(dependencies.config);
	std::string base_url = client::resolve_genius_base_url(dependencies.config.environment, config.port);
	const Command command = find_command(name);
	if (command == nullptr) throw UsageError("Unknown command: " + name + "\n" + cli_usage());

	const CliContext context{
		.config = config,
		.base_url = std::move(base_url),
		.fetch = net::or_default(std::move(dependencies.fetch)),
		.write_stdout = write_stdout,
		.make_pool = dependencies.make_pool ? std::move(dependencies.make_pool)
											: [] { return pg::make_pool_from_environment({ .capacity = CLI_POOL_CAPACITY }); },
		.make_llm = dependencies.make_llm ? std::move(dependencies.make_llm) : [&config] { return distill::create_distill_llm(config); },
		.clock = std::move(dependencies.clock),
	};
	return command(std::span(argv).subspan(1), context);
}

}
