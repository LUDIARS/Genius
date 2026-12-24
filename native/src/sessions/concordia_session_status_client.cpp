// Domain: session-discard
#include "sessions/concordia_session_status_client.hpp"

#include <stdexcept>
#include <utility>

#include "config/http_url.hpp"
#include "config/loopback_url.hpp"
#include "domain/safe_integer.hpp"
#include "net/response_json.hpp"
#include "text/js_uri.hpp"

namespace gn::sessions {
namespace {

constexpr std::int64_t DEFAULT_TIMEOUT_MS = 5000;

//Cc の session id は Lictor の lictor-<uuid>。パスへ載せる前に形を確かめる (/^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$/)
bool is_session_id(const std::string& value) {
	if (value.empty() || value.size() > 128) return false;
	const auto alnum = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
	if (!alnum(value[0])) return false;
	for (const char c : value) {
		if (!alnum(c) && c != '.' && c != '_' && c != '-') return false;
	}
	return true;
}

bool is_terminal(const std::string& status) { return status == "ended" || status == "lost" || status == "abandoned"; }
bool is_live(const std::string& status) { return status == "active" || status == "blocked"; }

}

ConcordiaSessionStatusClient::ConcordiaSessionStatusClient(ConcordiaSessionStatusClientOptions options)
	: origin_(config::assert_loopback_http_url(options.base_url, "notify.concordiaBaseUrl").origin()),
	  fetch_(net::or_default(std::move(options.fetch))) {
	const std::int64_t timeout_ms = options.timeout_ms.value_or(DEFAULT_TIMEOUT_MS);
	if (!domain::is_positive_safe_integer(timeout_ms)) throw std::invalid_argument("Concordia session timeoutMs must be a positive integer");
	timeout_ms_ = net::clamp_timeout_ms(timeout_ms);
}

SessionEndState ConcordiaSessionStatusClient::lookup(const std::string& session_id) {
	if (!is_session_id(session_id)) return SessionEndState::unknown("session id has an unexpected shape");
	//new URL("/v1/sessions/<id>", baseUrl) は baseUrl のパスを捨てて origin に付ける
	const std::string url = origin_ + "/v1/sessions/" + text::js_encode_uri_component(session_id);
	portus::FetchRequest request;
	request.method = "GET";
	request.timeout_ms = timeout_ms_;
	//return_redirects は既定の false: 3xx は FetchError (Node 版の redirect: "error" と同じく届かない扱い)
	portus::FetchResponse response;
	try {
		response = fetch_(url, request);
	} catch (const std::exception& error) {
		return SessionEndState::unknown(std::string("Concordia unreachable: ") + error.what());
	}
	if (response.status == 404) return SessionEndState::unknown("Concordia does not know the session (404)");
	if (!response.ok()) return SessionEndState::unknown("Concordia answered HTTP " + std::to_string(response.status));
	json::Value payload;
	try {
		payload = net::parse_response_json(response.body);
	} catch (const std::exception&) {
		return SessionEndState::unknown("Concordia returned a non-JSON session response");
	}
	const json::Value* session = payload.is_object() ? payload.find("session") : nullptr;
	const json::Value* status = session != nullptr && session->is_object() ? session->find("status") : nullptr;
	if (status == nullptr || !status->is_string()) return SessionEndState::unknown("Concordia session response has no status");
	const std::string& value = status->as_string();
	if (is_terminal(value)) return SessionEndState::ended(value);
	if (is_live(value)) return SessionEndState::live(value);
	return SessionEndState::unknown("Concordia reported an unrecognised status: " + value);
}

}
