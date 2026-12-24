// Domain: cli-and-eval
#pragma once
//genius のサブコマンド (src/cli.ts と src/commands/ の移植)。どれも終了コードを返し、失敗は例外 (引数の誤りは UsageError)
//  HTTP のコマンドは動いているサーバの API を叩く。reembed・categorize・seats propose・outcome followup・outcome propose は
//  大量の埋め戻しと手回しのためのもので、DB と判定の backend を直接使う
#include <span>
#include <string>

#include "commands/cli_context.hpp"

namespace gn::commands {

using Args = std::span<const std::string>;

int run_query_command(Args args, const CliContext& context);
int run_ingest_command(Args args, const CliContext& context);
int run_stats_command(Args args, const CliContext& context);
int run_feedback_command(Args args, const CliContext& context);
int run_reembed_command(Args args, const CliContext& context);
int run_categorize_command(Args args, const CliContext& context);
//set | get | stats | followup と、C++ 版だけの propose | proposals | confirm | correct | reject
int run_outcome_command(Args args, const CliContext& context);
//propose | list | confirm | reject
int run_seats_command(Args args, const CliContext& context);

}
