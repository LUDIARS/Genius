// Domain: active-questioning
#pragma once
//Genius のチャンネル (Concordia の genius) への口。補完質問の中継 (DiscordQuestionRelay) は ask と replies、
//「結果は?」の中継 (OutcomeFollowupRelay) は post と replies を使う。実体はどちらも ConcordiaQuestionChannel
#include <cstdint>
#include <string>
#include <vector>

#include "questions/concordia_chat_message.hpp"
#include "questions/question_types.hpp"

namespace gn::questions {

class ChatReplySource {
public:
	virtual ~ChatReplySource() = default;
	//since (Unix 秒) より後の返信。Genius 自身の投稿と in_reply_to の無い投稿は落としてある
	virtual std::vector<ConcordiaChatMessage> replies(std::int64_t since) = 0;
};

class QuestionChannel : public virtual ChatReplySource {
public:
	//質問を出し、メッセージ id を 10 進の文字列で返す
	virtual std::string ask(const QuestionRecord& question) = 0;
};

class GeniusChatChannel : public virtual ChatReplySource {
public:
	//整形済みの文面を出し、メッセージ id を 10 進の文字列で返す。何を載せてよいかは呼び出し側が決める
	virtual std::string post(const std::string& text) = 0;
};

}
