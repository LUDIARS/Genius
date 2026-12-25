// Domain: active-questioning
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Concordia の /v1/chat の応答。1 行 = 1 回の応答 (replies・post の順)
#include "fuzz_support.hpp"
#include "questions/concordia_chat_message.hpp"
#include "questions/concordia_question_channel.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	fuzz::LineReplies replies(fuzz::bytes_of(data, size));
	questions::ConcordiaQuestionChannel channel({ .base_url = "http://127.0.0.1:1", .fetch = replies.fetch(), .warning_sink = [](const std::string&) {} });
	fuzz::refuses<questions::ConcordiaChatShapeError, questions::ConcordiaQuestionChannelError>([&] {
		for (const auto& message : channel.replies(0)) {
			fuzz::require(message.id > 0 && message.channel == "genius", "a message has an id and the asked channel");
			const auto author = questions::reply_author_discord_user_id(message);
			fuzz::require(!author || !author->empty(), "an author id is not empty");
		}
	});
	fuzz::refuses<questions::ConcordiaChatShapeError, questions::ConcordiaQuestionChannelError>(
		[&] { fuzz::require(!channel.post("質問").empty(), "a posted message has an id"); });
	return 0;
}
