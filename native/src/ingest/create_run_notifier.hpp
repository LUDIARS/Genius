// Domain: notification
#pragma once
//失敗した run の通知を組み立てる (src/runtime/create-runtime.ts の createRunNotifier の移植)
//  無効は許すが黙らない (spec/feature/operations.md §4): 理由を 1 行出して nullptr を返す
#include <memory>

#include "config/types.hpp"
#include "ingest/concordia_run_notifier.hpp"
#include "log/warning_sink.hpp"

namespace gn::ingest {

//notify.concordiaBaseUrl が loopback でなければ config::ConfigError。warning_sink が空なら stderr
std::unique_ptr<ConcordiaRunNotifier> create_run_notifier(const config::GeniusConfig& config, net::Fetch fetch, const log::WarningSink& warning_sink);

}
