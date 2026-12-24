// Domain: active-questioning
#include "questions/concordia_chat_message.hpp"

#include <cmath>

#include "domain/safe_integer.hpp"

namespace gn::questions {
namespace {

[[noreturn]] void shape_error(std::string_view field) { throw ConcordiaChatShapeError("Concordia chat message has an unexpected " + std::string(field)); }

//z.number().int().positive()。JSON の数は double なので、整数で、安全な整数の範囲にあるものだけを受ける
std::int64_t positive_integer(const json::Value* value, std::string_view field) {
	if (value == nullptr || !value->is_number()) shape_error(field);
	const double number = value->as_number();
	if (!std::isfinite(number) || number != std::floor(number) || number <= 0 || number > static_cast<double>(domain::MAX_SAFE_INTEGER)) shape_error(field);
	return static_cast<std::int64_t>(number);
}

const std::string& required_string(const json::Value* value, std::string_view field) {
	if (value == nullptr || !value->is_string()) shape_error(field);
	return value->as_string();
}

//metadata: object (loose) | null | 無し。discord_user_id は 1 文字以上の文字列か、無し
std::optional<std::string> discord_user_id_of(const json::Value* metadata) {
	if (metadata == nullptr || metadata->is_null()) return std::nullopt;
	if (!metadata->is_object()) shape_error("metadata");
	const json::Value* user_id = metadata->find("discord_user_id");
	if (user_id == nullptr) return std::nullopt;
	if (!user_id->is_string() || user_id->as_string().empty()) shape_error("metadata.discord_user_id");
	return user_id->as_string();
}

}

ConcordiaChatMessage parse_concordia_chat_message(const json::Value& value, std::string_view expected_channel) {
	if (!value.is_object()) shape_error("message");
	ConcordiaChatMessage message;
	message.id = positive_integer(value.find("id"), "id");
	message.channel = required_string(value.find("channel"), "channel");
	if (message.channel != expected_channel) shape_error("channel");
	message.author_label = required_string(value.find("author_label"), "author_label");
	const json::Value* ts = value.find("ts");
	if (ts == nullptr || !ts->is_number()) shape_error("ts");
	message.ts = ts->as_number();
	message.text = required_string(value.find("text"), "text");
	const json::Value* in_reply_to = value.find("in_reply_to");
	if (in_reply_to == nullptr) shape_error("in_reply_to");
	if (!in_reply_to->is_null()) message.in_reply_to = positive_integer(in_reply_to, "in_reply_to");
	message.discord_user_id = discord_user_id_of(value.find("metadata"));
	return message;
}

std::optional<std::string> reply_author_discord_user_id(const ConcordiaChatMessage& message) { return message.discord_user_id; }

}
