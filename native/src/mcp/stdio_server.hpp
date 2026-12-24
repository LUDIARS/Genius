// Domain: external-supply
#pragma once
//MCP の stdio の通信: 1 行 1 件の JSON-RPC 2.0 を読み、応答を 1 行で書く (@modelcontextprotocol/sdk 1.29 の McpServer と同じ振る舞い)
//  - 道具の呼び出しは MAX_PARALLEL_CALLS 本までのスレッドで並べて行い、その間も ping などに答える
//  - 応答は出来た順。notifications/cancelled の来た呼び出しには応答しない
//  - JSON-RPC の形でない行は黙って読み飛ばす (種類だけを診断に出す)。入力が閉じたら、受けた呼び出しに答え終えてから戻る
#include <cstddef>
#include <functional>
#include <istream>
#include <ostream>
#include <string>

#include "json/value.hpp"
#include "log/warning_sink.hpp"

namespace gn::mcp {

inline constexpr std::size_t MAX_PARALLEL_CALLS = 4;

struct StdioServerOptions {
	std::string name;
	std::string version;
	json::Value tools;	//tools/list の配列
	//tools/call の result を返す。複数のスレッドから呼ばれる。例外は -32603 の応答になる
	std::function<json::Value(const std::string& name, const json::Value* arguments)> call;
	log::WarningSink diagnostics{};	//空なら標準エラー
};

//in が閉じるまで動く。out には JSON-RPC だけを書く
void run_stdio_server(const StdioServerOptions& options, std::istream& in, std::ostream& out);

}
