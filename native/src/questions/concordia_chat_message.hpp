// Domain: active-questioning
#pragma once
//Concordia の /v1/chat が返すメッセージ (src/questions/concordia-question-channel.ts の chatMessageSchema)
//  受ける形は Concordia の正本 src/api/chat.ts の serialize() に合わせる。id は数で返るので、questions.discord_message_id
//  (TEXT) へ入れるときは 10 進の文字列にする
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "json/value.hpp"

namespace gn::questions {

struct ConcordiaChatMessage {
	std::int64_t id = 0;
	std::string channel;
	std::string author_label;
	double ts = 0;	//Unix 秒 (Concordia が保存する単位)
	std::string text;
	std::optional<std::int64_t> in_reply_to;
	//Concordia が ingress で載せる出自。Discord から来たものなら Discord の user id が入る (Concordia src/discord/ingress.ts)。
	//判断者を同定する唯一の安定した鍵 (author_label は表示名なので当てにしない)
	std::optional<std::string> discord_user_id;

	bool operator==(const ConcordiaChatMessage&) const = default;
};

//応答の形が違う (zod の parse の失敗に当たる)。応答本文は載せない
class ConcordiaChatShapeError : public std::runtime_error {
public:
	explicit ConcordiaChatShapeError(const std::string& message) : std::runtime_error(message) {}
};

//1 件のメッセージを読む。channel は expected_channel でなければ ConcordiaChatShapeError。
//ほかの key は zod の .loose() と同じく読み捨てる
ConcordiaChatMessage parse_concordia_chat_message(const json::Value& value, std::string_view expected_channel);

//返信の投稿者を Discord の user id で同定する (取れなければ nullopt)。表示名は本人が変えられるので判断者の判定に使わない。
//id が取れない返信は「誰の判断か確定できない」ものとして扱う
//@implements SPEC-GENIUS-ACTIVE-QUESTION-ANSWER
std::optional<std::string> reply_author_discord_user_id(const ConcordiaChatMessage& message);

}
