// Domain: elegantia-route
#include "elegantia/elegantia_client.hpp"

#include <utility>

#include "config/loopback_url.hpp"
#include "domain/safe_integer.hpp"
#include "json/stringify.hpp"
#include "net/response_json.hpp"

namespace gn::elegantia {
namespace {

constexpr std::string_view PATH = "/api/antipatterns";

ElegantiaRequestError request_error(std::string_view detail) { return ElegantiaRequestError("Elegantia " + std::string(PATH) + " " + std::string(detail)); }

}

ElegantiaClient::ElegantiaClient(ElegantiaClientOptions options)
	//new URL("/api/antipatterns", baseUrl) は baseUrl のパスを捨てて origin に付ける
	: url_(config::assert_loopback_http_url(options.base_url, "elegantia baseUrl").origin() + std::string(PATH)),
	  fetch_(net::or_default(std::move(options.fetch))) {
	if (!domain::is_positive_safe_integer(options.timeout_ms)) throw std::invalid_argument("elegantia timeoutMs must be a positive integer");
	timeout_ms_ = net::clamp_timeout_ms(options.timeout_ms);
}

ElegantiaRegistration ElegantiaClient::register_antipattern(const ElegantiaAntipatternInput& input) {
	portus::FetchRequest request;
	request.method = "POST";
	request.headers.push_back({ "content-type", "application/json" });
	request.body = json::stringify(antipattern_payload_json(input));
	request.timeout_ms = timeout_ms_;
	//return_redirects は既定の false: 3xx は FetchError (Node 版の redirect: "error" と同じく届かない扱い)
	portus::FetchResponse response;
	try {
		response = fetch_(url_, request);
	} catch (const std::exception&) {
		throw request_error("is unreachable");
	}
	if (response.status != 200 && response.status != 201) throw request_error("answered HTTP " + std::to_string(response.status));
	json::Value payload;
	try {
		payload = net::parse_response_json(response.body);
	} catch (const std::exception&) {
		throw request_error("returned invalid JSON");
	}
	//{ id: string (1 文字以上), created: boolean }。余分な key は zod の z.object と同じく読み捨てる
	const json::Value* id = payload.find("id");
	const json::Value* created = payload.find("created");
	if (id == nullptr || !id->is_string() || id->as_string().empty() || created == nullptr || !created->is_bool()) {
		throw request_error("returned an unexpected response shape");
	}
	return { .id = id->as_string(), .created = created->as_bool() };
}

}
