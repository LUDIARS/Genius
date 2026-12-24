// Domain: judgment-outcome
#pragma once
//S1-2 — 判断から既定で 14 日後に genius のチャンネルで「結果は?」を訊き、判断者本人の返信で outcome を埋める
//(src/outcome/outcome-followup-relay.ts の移植、spec/feature/judgment-outcome.md §3)
//  配信の経路は補完質問 (DiscordQuestionRelay) と同じ Concordia の genius のチャンネル。返信は自分が出したメッセージ id への
//  in_reply_to だけを採るので、同じチャンネルに流れる補完質問への返信と取り違えない。DB の口は関数で受け取る
//@implements SPEC-GENIUS-OUTCOME-FOLLOWUP
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "clock/now_ms.hpp"
#include "domain/card.hpp"
#include "domain/outcome.hpp"
#include "domain/outcome_proposal.hpp"
#include "log/warning_sink.hpp"
#include "outcome/followup_window.hpp"
#include "outcome/pg_outcome_followup_repository.hpp"
#include "questions/question_channel_ports.hpp"

namespace gn::outcome {

struct OutcomeFollowupRelayResult {
	std::int64_t asked = 0;
	std::int64_t recorded = 0;

	bool operator==(const OutcomeFollowupRelayResult&) const = default;
};

//配信の記録の口 (PgOutcomeFollowupRepository の同名のメソッド)
struct OutcomeFollowupPorts {
	std::function<std::vector<domain::CloneCard>(const FollowupWindow& window, std::int64_t limit)> list_due;
	std::function<void(const std::string& card_id, const std::string& discord_message_id)> mark_asked;
	std::function<std::optional<OutcomeFollowup>(const std::string& discord_message_id)> find_by_discord_message_id;
	std::function<void(const std::string& card_id)> mark_answered;
	std::function<std::optional<std::int64_t>()> earliest_outstanding_asked_at;
};

//行動ログからの案の口 (OutcomeProposalService の同名のメソッド、spec/feature/outcome-lifelog.md §6.2)
struct OutcomeProposalPorts {
	std::function<std::optional<domain::OutcomeProposal>(const std::string& card_id)> get;
	std::function<void(const std::string& card_id, const domain::OutcomeProposalDecision& decision)> decide;
};

struct OutcomeFollowupRelayOptions {
	std::shared_ptr<questions::GeniusChatChannel> channel;	//空なら std::invalid_argument
	OutcomeFollowupPorts followups;
	std::function<std::optional<domain::CloneCard>(const std::string& id)> card_by_id;
	//CardOutcomeService::record (via は "discord")
	std::function<void(const std::string& card_id, const domain::RecordOutcomeInput& input, const std::string& via)> record_outcome;
	std::int64_t delay_days = 0;
	std::int64_t window_days = 0;
	std::int64_t max_per_run = 0;
	//判断者の Discord の user id。nullopt なら返信は取り込まない (補完質問と同じ規則)
	std::optional<std::string> decider_discord_user_id;
	clock::Clock clock{};
	log::WarningSink warning_sink;	//空なら stderr
	//無ければ案の欄を出さず、返信は今の書式だけを読む (Node 版と同じ動き)
	std::optional<OutcomeProposalPorts> proposals{};
};

class OutcomeFollowupRelay {
public:
	//口のどれかが空なら std::invalid_argument
	explicit OutcomeFollowupRelay(OutcomeFollowupRelayOptions options);

	//配信 1 回 + 回収 1 回。1 件の失敗でほかを止めない
	OutcomeFollowupRelayResult run();

private:
	std::int64_t publish();
	std::int64_t collect();
	std::string followup_text(const domain::CloneCard& card);
	//案への返信なら当てて true を recorded に返す。案への返信でなければ nullopt
	std::optional<bool> apply_proposal_reply(const std::string& card_id, const std::string& text);
	//確定を待つ案があれば correct として、無ければ今までどおり outcome に書く
	void record(const std::string& card_id, const domain::RecordOutcomeInput& input);

	OutcomeFollowupRelayOptions options_;
};

}
