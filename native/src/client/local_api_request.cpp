// Domain: http-api
#include "client/local_api_request.hpp"

#include "json/stringify.hpp"
#include "net/response_json.hpp"

namespace gn::client {

portus::FetchRequest local_api_request(const char* method, const json::Value* body) {
	portus::FetchRequest request;
	request.method = method;
	request.timeout_ms = LOCAL_API_TIMEOUT_MS;
	request.max_response_bytes = MAX_LOCAL_API_RESPONSE_BYTES;
	if (body != nullptr) {
		request.headers.emplace_back("content-type", "application/json");
		request.body = json::stringify(*body);
	}
	return request;
}

json::Value parse_local_api_body(std::string_view body) { return net::parse_response_json(body); }

}
