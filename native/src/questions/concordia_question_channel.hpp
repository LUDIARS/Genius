// Domain: active-questioning
#pragma once
//Q6 — 質問を Genius の専用チャンネルへ出し、返信を拾ってくる経路 (src/questions/concordia-question-channel.ts の移植、
//spec/feature/active-questioning.md §3.2)
//  送るのは質問文と context だけ。カード本文・sourceRef・絶対パス・query_log の生の文面は載せない。genius は channel-archives
//  の対象外なので、ここへ出した内容は Genius の Tier 1 の取り込みへ戻ってこない
//@implements SPEC-GENIUS-ACTIVE-QUESTION-DISCORD
#include <stdexcept>
#include <string>

#include "log/warning_sink.hpp"
#include "net/fetch.hpp"
#include "questions/question_channel_ports.hpp"

namespace gn::questions {

//Concordia への要求が届かない・2xx でない・本文が JSON でない
class ConcordiaQuestionChannelError : public std::runtime_error {
public:
	explicit ConcordiaQuestionChannelError(const std::string& message) : std::runtime_error(message) {}
};

//sensitive な質問を genius 以外のチャンネルへ出そうとした。Discord はループバックの外へ出る唯一の経路なので、
//格下げや切り詰めではなく断る (§3.2)
class SensitiveQuestionEgressError : public std::runtime_error {
public:
	explicit SensitiveQuestionEgressError(const std::string& question_id);
};

//矛盾の質問は勝ちカードを選ぶ必要があるので WebUI で答える
class UnsupportedQuestionEgressError : public std::runtime_error {
public:
	explicit UnsupportedQuestionEgressError(const std::string& question_id);
};

struct ConcordiaQuestionChannelOptions {
	std::string base_url;	//loopback だけ (genius.config.json の notify.concordiaBaseUrl)
	net::Fetch fetch{};
	log::WarningSink warning_sink;	//空なら stderr
};

class ConcordiaQuestionChannel final : public QuestionChannel, public GeniusChatChannel {
public:
	//base_url が loopback でなければ config::ConfigError
	explicit ConcordiaQuestionChannel(ConcordiaQuestionChannelOptions options);

	//矛盾の質問は UnsupportedQuestionEgressError。届かなければ ConcordiaQuestionChannelError、応答の形が違えば ConcordiaChatShapeError
	std::string ask(const QuestionRecord& question) override;
	std::string post(const std::string& text) override;
	//Concordia は新しい順に上限 200 件までしか返さず、前へ辿る cursor を持たない。上限まで返ったら古い返信が漏れているかもしれないので警告する
	std::vector<ConcordiaChatMessage> replies(std::int64_t since) override;

private:
	json::Value request(const std::string& url, const portus::FetchRequest& request);

	std::string chat_url_;
	net::Fetch fetch_;
	log::WarningSink warning_sink_;
};

//@implements SPEC-GENIUS-ACTIVE-QUESTION-DISCORD
std::string format_question_text(const QuestionRecord& question);

}
