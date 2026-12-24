// Domain: session-discard
#pragma once
//GET /v1/sessions/:id (Concordia の正本 src/api/sessions/lifecycle.ts) でセッションが終わったかを引く
//(src/sessions/concordia-session-status.ts)。応答の session.status だけを読み、本文・イベントは使わない
#include <cstdint>
#include <optional>
#include <string>

#include "net/fetch.hpp"
#include "sessions/session_status.hpp"

namespace gn::sessions {

struct ConcordiaSessionStatusClientOptions {
	std::string base_url;	//loopback だけ (genius.config.json の notify.concordiaBaseUrl)
	net::Fetch fetch{};
	std::optional<std::int64_t> timeout_ms{};	//既定 5000
};

class ConcordiaSessionStatusClient final : public SessionStatusLookup {
public:
	//base_url が loopback でなければ config::ConfigError、timeout が正の安全な整数でなければ std::invalid_argument
	explicit ConcordiaSessionStatusClient(ConcordiaSessionStatusClientOptions options);

	SessionEndState lookup(const std::string& session_id) override;

private:
	std::string origin_;
	net::Fetch fetch_;
	int timeout_ms_;
};

}
