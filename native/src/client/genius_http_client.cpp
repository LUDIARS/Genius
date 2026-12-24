// Domain: http-api
#include "client/genius_http_client.hpp"

#include <utility>

#include "client/base_url.hpp"
#include "client/contracts.hpp"
#include "client/local_api_request.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "text/js_uri.hpp"

namespace gn::client {
namespace {

//応答を約束の形に読む。約束と違えば GeniusHttpClientError
template <class Parse>
json::Value read_contract(const json::Value& body, const std::string& label, Parse parse) {
	try {
		return parse(body);
	} catch (const ResponseContractError& error) {
		throw GeniusHttpClientError(label + " returned an invalid response: " + error.what());
	}
}

}

GeniusHttpClient::GeniusHttpClient(GeniusHttpClientOptions options)
	: base_url_(normalize_loopback_base_url(options.base_url)), fetch_(net::or_default(std::move(options.fetch))) {}

json::Value GeniusHttpClient::query(const json::Value& input) const {
	const std::string label = "Genius query";
	const json::Value validated = parse_query_input(input);
	return read_contract(request("/api/clone/query", "POST", &validated, label), label, parse_query_result);
}

std::vector<json::Value> GeniusHttpClient::query_many(std::span<const json::Value> inputs) const {
	if (inputs.empty()) return {};
	const std::string label = "Genius batch query";
	json::Value::Array queries;
	for (const json::Value& input : inputs) queries.push_back(parse_query_input(input));
	json::Value body = json::Value::object();
	body.set("queries", json::Value(std::move(queries)));
	const json::Value parsed = read_contract(request("/api/clone/query-batch", "POST", &body, label), label, parse_query_batch_result);
	const json::Value::Array& results = parsed.find("results")->as_array();
	if (results.size() != inputs.size()) {
		throw GeniusHttpClientError(label + " returned " + std::to_string(results.size()) + " results for " + std::to_string(inputs.size()) + " inputs");
	}
	return results;
}

json::Value GeniusHttpClient::get_ingest_run(const std::string& id) const {
	const std::string label = "Genius ingest run status";
	return read_contract(request("/api/clone/ingest/runs/" + text::js_encode_uri_component(id), "GET", nullptr, label), label, parse_ingest_run);
}

json::Value GeniusHttpClient::send_card_feedback(const json::Value& input, bool public_only) const {
	const std::string label = "Genius card feedback";
	json::Value body = parse_feedback_input(input);
	const std::string path = "/api/clone/cards/" + text::js_encode_uri_component(body.find("cardId")->as_string()) + "/feedback";
	if (public_only) body.set("publicOnly", true);
	return read_contract(request(path, "POST", &body, label), label, parse_feedback_result);
}

json::Value GeniusHttpClient::request(const std::string& path, const char* method, const json::Value* body, const std::string& label) const {
	portus::FetchRequest request = local_api_request(method, body);
	request.headers.emplace_back("accept", "application/json");
	portus::FetchResponse response;
	try {
		response = fetch_(base_url_ + path, request);
	} catch (const std::exception& error) {
		throw GeniusHttpClientError("Genius request failed: " + path + " (" + error.what() + ")");
	}
	if (!response.ok()) throw GeniusHttpClientError(label + " failed with HTTP " + std::to_string(response.status), response.status);
	try {
		return parse_local_api_body(response.body);
	} catch (const json::ParseError&) {
		throw GeniusHttpClientError(label + " returned invalid JSON");
	}
}

GeniusHttpClient create_genius_http_client(const config::LoadConfigOptions& options, net::Fetch fetch) {
	const config::EnvironmentLookup environment = options.environment ? options.environment : config::process_environment();
	std::optional<int> configured_port;
	if (!environment("GENIUS_BASE_URL")) configured_port = config::load_config(options).port;
	return GeniusHttpClient({ .base_url = resolve_genius_base_url(environment, configured_port), .fetch = std::move(fetch) });
}

}
