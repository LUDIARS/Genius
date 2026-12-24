// Domain: cli-and-eval
#pragma once
//genius eval: 正解データで検索の再現率 (recall@8) を測る (src/eval/cli.ts の移植)
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "config/load_config.hpp"
#include "eval/recall.hpp"
#include "net/fetch.hpp"

namespace gn::commands {

struct EvalDependencies {
	config::LoadConfigOptions config{};	//cwd は --gold の相対パスの起点にも使う
	net::Fetch fetch{};
	eval::RecallQuery query{};	//空なら動いているサーバへ query-batch を送る
	std::function<void(const std::string& text)> write_stdout{};	//空なら標準出力
};

//正解データが無ければその旨を出して 0 (サーバへは何も送らない)。失敗は例外
int run_eval_command(const std::vector<std::string>& args, EvalDependencies dependencies = {});

}
