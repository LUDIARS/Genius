// Domain: session-discard
//@spec SPEC-GENIUS-NATIVE-FUZZ
//Concordia のセッションの応答。1 行目は session の id、残りは応答の本文
#include "fuzz_support.hpp"
#include "sessions/concordia_session_status_client.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string input = fuzz::bytes_of(data, size);
	std::string_view rest = input;
	const std::string session_id(fuzz::take_line(rest));
	sessions::ConcordiaSessionStatusClient client({ .base_url = "http://127.0.0.1:1", .fetch = fuzz::reply_with(std::string(rest)) });
	const sessions::SessionEndState state = client.lookup(session_id);	//失敗も投げずに unknown で返す
	const bool known = state.state == sessions::SESSION_ENDED || state.state == sessions::SESSION_LIVE;
	fuzz::require(known || state.state == sessions::SESSION_UNKNOWN, "the state is ended, live or unknown");
	fuzz::require(known ? !state.status.empty() : !state.reason.empty(), "a known state has a status, an unknown one a reason");
	return 0;
}
