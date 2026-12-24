// Domain: http-api
#include "api/http_message.hpp"

#include <portus/util.hpp>

#include "api/input_reader.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "net/response_json.hpp"

namespace gn::api {
namespace {

//decodeURIComponent。+ は先に空白へ。不正な % 列や UTF-8 なら元の綴り
std::string decode_component(std::string_view raw) {
	std::string spaced(raw);
	for (char& c : spaced) {
		if (c == '+') c = ' ';
	}
	std::string decoded;
	return portus::percent_decode_strict(spaced, decoded) ? decoded : spaced;
}

}

ApiResponse json_response(const json::Value& body, int status) {
	return { .status = status, .body = json::stringify(body), .headers = { { "content-type", "application/json" } } };
}

ApiResponse error_response(const std::string& message, int status) {
	json::Value body = json::Value::object();
	body.set("error", message);
	return json_response(body, status);
}

json::Value parse_query(std::string_view query) {
	json::Value out = json::Value::object();
	while (!query.empty()) {
		const std::size_t end = query.find('&');
		const std::string_view pair = query.substr(0, end);
		query = end == std::string_view::npos ? std::string_view() : query.substr(end + 1);
		const std::size_t equals = pair.find('=');
		std::string name = decode_component(pair.substr(0, equals));
		if (name.empty() || out.find(name) != nullptr) continue;
		out.set(std::move(name), equals == std::string_view::npos ? std::string() : decode_component(pair.substr(equals + 1)));
	}
	return out;
}

json::Value read_json(const ApiRequest& request) {
	try {
		return net::parse_response_json(request.body);
	} catch (const json::ParseError&) {
		throw ApiInputError("Request body must contain valid JSON");
	}
}

}
