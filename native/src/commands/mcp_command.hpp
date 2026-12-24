// Domain: cli-and-eval
#pragma once
//genius mcp: 標準入出力の MCP サーバ (src/mcp/server.ts の移植)。Genius のサーバへ HTTP で繋ぐ
#include <istream>
#include <ostream>

#include "config/load_config.hpp"
#include "log/warning_sink.hpp"
#include "net/fetch.hpp"

namespace gn::commands {

struct McpDependencies {
	config::LoadConfigOptions config{};	//GENIUS_BASE_URL があれば設定ファイルは読まない
	net::Fetch fetch{};
	log::WarningSink diagnostics{};	//空なら標準エラー
};

//in が閉じるまで動いて 0 を返す。設定の誤りは例外
int run_mcp_command(std::istream& in, std::ostream& out, McpDependencies dependencies = {});

}
