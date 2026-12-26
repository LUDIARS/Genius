// Domain: cli-and-eval
#pragma once
//genius serve: HTTP のサーバを動かし、止める合図で閉じる (src/server.ts の移植)
//@implements SPEC-GENIUS-HTTP-ORIGIN-BOUNDARY
#include <functional>
#include <ostream>
#include <string>

#include "runtime/genius_runtime.hpp"

namespace gn::commands {

struct ServeOptions {
	runtime::RuntimeOptions runtime{};
	//止める合図を待ち、その名前を返す。空なら SIGINT / SIGTERM。待ち受けが始まってから呼ぶ (引数は待ち受けたポート)
	std::function<std::string(int port)> wait_for_stop{};
	//サービス間の接続の、同じ PC での名前。空なら genius。並べて動かす試験だけが替える
	std::string service_link_name{};
};

//正常に閉じれば 0、起動か停止に失敗すれば 1
int run_serve_command(ServeOptions options, std::ostream& err);

}
