// Domain: session-discard
#pragma once
//カードの source_ref から元の Concordia のセッションを引く (src/sessions/transcript-session-origins.ts、operations.md §14)
//  蒸留のカードの source_ref は "<source>:<locator>#card-sha256-..."。source が transcript を読めるリーダに当たるときだけ、その
//  locator の transcript から session id を引く。それ以外 (memory・review・interview の回答・手入力) は元のセッションを持たない
#include <functional>
#include <map>
#include <optional>
#include <string>

namespace gn::sessions {

//transcript を読めるリーダの locator → Concordia の session id (引けなければ std::nullopt。読めなければ投げる)
using TranscriptSessionPort = std::function<std::optional<std::string>(const std::string& locator)>;

class SessionOriginResolver {
public:
	virtual ~SessionOriginResolver() = default;
	virtual std::optional<std::string> session_id_for_source_ref(const std::string& source_ref) = 0;
};

class TranscriptSessionOrigins final : public SessionOriginResolver {
public:
	explicit TranscriptSessionOrigins(std::map<std::string, TranscriptSessionPort> ports);

	std::optional<std::string> session_id_for_source_ref(const std::string& source_ref) override;

private:
	std::map<std::string, TranscriptSessionPort> ports_;
};

}
