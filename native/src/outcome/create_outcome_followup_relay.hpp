// Domain: judgment-outcome
#pragma once
//「結果は?」の配信の経路を組み立てる (src/outcome/create-outcome-followup-relay.ts の移植、spec/feature/judgment-outcome.md §3.4)
//  無効は許すが黙らない: 補完質問と同じく理由を 1 行出して nullptr を返す。DB の口は呼び出し側 (配線) が渡す
//@implements SPEC-GENIUS-OUTCOME-FOLLOWUP
#include <memory>

#include "config/types.hpp"
#include "log/warning_sink.hpp"
#include "net/fetch.hpp"
#include "outcome/outcome_followup_relay.hpp"

namespace gn::outcome {

//設定から決まらない部分
struct OutcomeFollowupRelayWiring {
	OutcomeFollowupPorts followups;
	std::function<std::optional<domain::CloneCard>(const std::string& id)> card_by_id;
	std::function<void(const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via)> record_outcome;
	net::Fetch fetch{};	//Concordia への HTTP。空なら portus::fetch
	clock::Clock clock{};
	log::WarningSink warning_sink;	//空なら stderr
	std::optional<OutcomeProposalPorts> proposals{};	//行動ログからの案が無効なら無い
};

//無効なら警告を 1 行出して nullptr。有効なら Concordia の genius のチャンネルへ出す relay
//(notify.concordiaBaseUrl が loopback でなければ config::ConfigError)
std::unique_ptr<OutcomeFollowupRelay> create_outcome_followup_relay(const config::GeniusConfig& config, OutcomeFollowupRelayWiring wiring);

}
