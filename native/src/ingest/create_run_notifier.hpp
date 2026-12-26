// Domain: notification
#pragma once
//失敗した run の通知を組み立てる (src/runtime/create-runtime.ts の createRunNotifier の移植)
//  無効は許すが黙らない (spec/feature/operations.md §4): 理由を 1 行出して nullptr を返す
#include <memory>
#include <string>

#include "config/environment.hpp"
#include "config/types.hpp"
#include "ingest/concordia_run_notifier.hpp"
#include "log/warning_sink.hpp"

namespace gn::ingest {

inline constexpr const char* CONCORDIA_CLIENT_TOKEN_VARIABLE = "GENIUS_CONCORDIA_CLIENT_TOKEN";

//Concordia が Genius に渡した鍵。無ければ空。空白だけ・印字できない字を含むなら config::ConfigError (値は文面に入れない)
std::string read_concordia_client_token(const config::EnvironmentLookup& environment);

//notify.concordiaBaseUrl が loopback でなければ config::ConfigError。warning_sink が空なら stderr。
//client_token があれば C++ 版の Concordia の知らせの口へ送る
std::unique_ptr<ConcordiaRunNotifier> create_run_notifier(const config::GeniusConfig& config, net::Fetch fetch, const log::WarningSink& warning_sink,
	const std::string& client_token = {});

}
