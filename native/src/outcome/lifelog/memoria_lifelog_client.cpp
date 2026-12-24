// Domain: judgment-outcome
#include "outcome/lifelog/memoria_lifelog_client.hpp"

#include <utility>

#include "config/loopback_url.hpp"
#include "json/parse.hpp"
#include "net/response_json.hpp"

namespace gn::outcome {
namespace {

constexpr std::int64_t DEFAULT_TIMEOUT_MS = 30'000;

//検索語や日付の付いた query は文面に出さない (path だけで場所は分かる)
std::string path_of(const std::string& endpoint) { return endpoint.substr(0, endpoint.find('?')); }

}

MemoriaLifelogClient::MemoriaLifelogClient(MemoriaLifelogClientOptions options)
	: base_url_(config::normalize_loopback_http_url(options.base_url, "Memoria baseUrl")), fetch_(net::or_default(std::move(options.fetch))) {
	const std::int64_t timeout_ms = options.timeout_ms.value_or(DEFAULT_TIMEOUT_MS);
	if (timeout_ms <= 0) throw std::invalid_argument("Memoria timeoutMs must be a positive integer");
	timeout_ms_ = net::clamp_timeout_ms(timeout_ms);
}

std::optional<json::Value> MemoriaLifelogClient::get(const std::string& endpoint) const {
	portus::FetchRequest request;
	request.method = "GET";
	request.headers.push_back({ "accept", "application/json" });
	request.timeout_ms = timeout_ms_;
	portus::FetchResponse response;
	try {
		response = fetch_(base_url_ + endpoint, request);
	} catch (const std::exception&) {
		throw LifelogReadError("Memoria GET failed: " + path_of(endpoint));
	}
	if (response.status == 404) return std::nullopt;
	if (!response.ok()) throw LifelogReadError("Memoria GET " + path_of(endpoint) + " returned HTTP " + std::to_string(response.status));
	json::Value payload;
	try {
		payload = net::parse_response_json(response.body);
	} catch (const json::ParseError&) {
		throw LifelogReadError("Memoria GET " + path_of(endpoint) + " returned malformed JSON");
	}
	if (!payload.is_object()) throw LifelogReadError("Memoria GET " + path_of(endpoint) + " must return an object");
	return payload;
}

}
