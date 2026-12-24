// Domain: session-discard
#pragma once
//Concordia が持つセッションの終わりの状態 (src/sessions/concordia-session-status.ts、spec/feature/operations.md §14)
//  ended: 終端の状態 (ended / lost / abandoned)。live: まだ終わっていない (active / blocked)。
//  unknown: 届かない・未登録 (404)・想定外の応答。終わった扱いにしない (確かめられなかったものを捨てると、まだ答えが来るかも
//  しれない判断を失う)
#include <string>
#include <string_view>

namespace gn::sessions {

inline constexpr std::string_view SESSION_ENDED = "ended";
inline constexpr std::string_view SESSION_LIVE = "live";
inline constexpr std::string_view SESSION_UNKNOWN = "unknown";

struct SessionEndState {
	std::string state;	//"ended" | "live" | "unknown"
	std::string status;	//ended / live のとき Concordia の status。unknown なら空
	std::string reason;	//unknown のときの理由。それ以外は空

	static SessionEndState ended(std::string status) { return { std::string(SESSION_ENDED), std::move(status), {} }; }
	static SessionEndState live(std::string status) { return { std::string(SESSION_LIVE), std::move(status), {} }; }
	static SessionEndState unknown(std::string reason) { return { std::string(SESSION_UNKNOWN), {}, std::move(reason) }; }

	bool operator==(const SessionEndState&) const = default;
};

class SessionStatusLookup {
public:
	virtual ~SessionStatusLookup() = default;
	//失敗は投げずに unknown と理由で返す
	virtual SessionEndState lookup(const std::string& session_id) = 0;
};

}
