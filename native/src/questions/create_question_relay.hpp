// Domain: active-questioning
#pragma once
//補完質問の Discord の経路を組み立てる (src/runtime/create-runtime.ts の createQuestionRelay の移植)
//  無効は許すが黙らない: 理由を 1 行出して nullptr を返す。判断者が未設定なら、質問は出すが回答は取り込まない
//  (判断者が決まらないまま取り込むと別の人の判断がクローンへ混ざる、§4) ことを 1 行出す
//@implements SPEC-GENIUS-ACTIVE-QUESTION-DISCORD
#include <functional>
#include <memory>

#include "config/types.hpp"
#include "log/warning_sink.hpp"
#include "net/fetch.hpp"
#include "questions/discord_question_relay.hpp"

namespace gn::questions {

//設定から決まらない部分
struct QuestionRelayWiring {
	std::function<void(const AnswerQuestionInput& input)> answer;
	DiscordQuestionQueuePorts queue;
	net::Fetch fetch{};	//Concordia への HTTP。空なら portus::fetch
	log::WarningSink warning_sink;	//空なら stderr
};

//(notify.concordiaBaseUrl が loopback でなければ config::ConfigError)
std::unique_ptr<DiscordQuestionRelay> create_question_relay(const config::GeniusConfig& config, QuestionRelayWiring wiring);

}
