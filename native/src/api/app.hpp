// Domain: http-api
#pragma once
//HTTP API の入口 (src/api/app.ts の移植、W5)。/ui/ は移さない (計画書の「決まったこと」)
//  順は Node 版と同じ: Origin の検査 → 書き込みの Content-Type → 本文の上限 → 経路。どの応答も JSON で、CORS の見出しは付けない
//  (別の origin からの読みは、見出しが無いことで断る。足さないこと。spec/feature/operations.md §5)
//  応答の文面: 入力の誤りは 400、知らない経路は 404、想定外の例外は 500 (中身は警告の口へだけ出す)
#include <cstddef>
#include <string>
#include <vector>

#include "api/http_message.hpp"
#include "api/router.hpp"
#include "api/services.hpp"
#include "log/warning_sink.hpp"

namespace gn::api {

inline constexpr std::size_t MAX_API_BODY_BYTES = 512 * 1024;

struct ApiAppOptions {
	//server.allowedOrigins。空なら loopback の Origin だけを受ける
	std::vector<std::string> allowed_origins{};
	log::WarningSink warning_sink{};	//空なら stderr
};

class ApiApp {
public:
	explicit ApiApp(ApiServices services, ApiAppOptions options = {});

	//別々のスレッドから同時に呼んでよい。例外は投げない
	ApiResponse handle(ApiRequest request) const;

private:
	ApiResponse guarded(ApiRequest& request) const;

	ApiRouter router_;
	ApiAppOptions options_;
};

}
