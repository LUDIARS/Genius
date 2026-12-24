// Domain: cli-and-eval
#pragma once
//genius のコマンドの入口 (src/cli.ts の runCli の移植)。設定を読み、サブコマンドへ振り分ける
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "commands/cli_context.hpp"
#include "config/load_config.hpp"

namespace gn::commands {

//空のものは本番の既定 (プロセスの環境変数・portus::fetch・標準出力・GENIUS_DATABASE_URL・設定の backend)
struct CliDependencies {
	config::LoadConfigOptions config{};
	net::Fetch fetch{};
	std::function<void(const std::string& text)> write_stdout{};
	std::function<std::unique_ptr<portus::DbPool>()> make_pool{};
	std::function<std::unique_ptr<distill::DistillLlm>()> make_llm{};
	clock::Clock clock{};
};

//使い方の文
std::string cli_usage();

//argv はコマンドの名前から後ろ (UTF-8)。終了コードを返し、失敗は例外
int run_cli(const std::vector<std::string>& argv, CliDependencies dependencies = {});

}
