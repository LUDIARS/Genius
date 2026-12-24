// Domain: judgment-outcome
#pragma once
//「結果は?」の配信 (OutcomeFollowupRelay) を PostgreSQL の repository につなぐ。ingest の後の処理と `genius outcome followup` が使う
//  どの口も呼び出しごとに pool から接続を借りる。行動ログからの案の欄は、案づくりが設定で有効なときだけ付ける
//@implements SPEC-GENIUS-OUTCOME-FOLLOWUP
#include <memory>

#include <portus/db.hpp>

#include "clock/now_ms.hpp"
#include "config/types.hpp"
#include "log/warning_sink.hpp"
#include "net/fetch.hpp"

namespace gn::outcome {
class OutcomeFollowupRelay;
}

namespace gn::runtime {

//設定で無効なら警告を 1 行出して nullptr。pool は返した relay より長く生きること
std::unique_ptr<outcome::OutcomeFollowupRelay> create_wired_followup_relay(const config::GeniusConfig& config, portus::DbPool& pool,
	net::Fetch fetch = {}, clock::Clock clock = {}, log::WarningSink warning_sink = {});

}
