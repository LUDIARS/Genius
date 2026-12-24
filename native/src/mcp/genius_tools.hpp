// Domain: external-supply
#pragma once
//MCP の道具の呼び出し (src/mcp/create-server.ts の移植)。public のカードだけを、id・出典・時刻を落として返す。
//失敗の中身は呼び出し元へ返さず、種類だけを診断 (標準エラー) に出す
//@implements SPEC-GENIUS-CARD-FEEDBACK-HTTP
#include <string>

#include "client/genius_http_client.hpp"
#include "json/value.hpp"
#include "log/warning_sink.hpp"

namespace gn::mcp {

class GeniusTools {
public:
	//diagnostics が空なら標準エラー
	explicit GeniusTools(client::GeniusHttpClient client, log::WarningSink diagnostics = {});

	//tools/call の result。知らない道具・入力の誤り・呼び出しの失敗は isError の result (JSON-RPC のエラーにはしない)。
	//arguments が nullptr は「渡されなかった」。複数のスレッドから同時に呼んでよい
	json::Value call(const std::string& name, const json::Value* arguments) const;

private:
	json::Value query(const json::Value* arguments) const;
	json::Value feedback(const json::Value* arguments) const;

	client::GeniusHttpClient client_;
	log::WarningSink diagnostics_;
};

}
