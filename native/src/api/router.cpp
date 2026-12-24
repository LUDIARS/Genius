// Domain: http-api
//@spec HTTP API (port 4230, Hono)
#include "api/router.hpp"

#include <utility>

#include <portus/util.hpp>

namespace gn::api {
namespace {

//"/a/b" → ["a", "b"]。空の区切りも残す
std::vector<std::string> split(std::string_view path) {
	std::vector<std::string> segments;
	if (path.starts_with('/')) path.remove_prefix(1);
	for (;;) {
		const std::size_t slash = path.find('/');
		segments.emplace_back(path.substr(0, slash));
		if (slash == std::string_view::npos) return segments;
		path.remove_prefix(slash + 1);
	}
}

}

void ApiRouter::add(std::string method, std::string_view pattern, ApiHandler handler) {
	routes_.push_back({ .method = std::move(method), .segments = split(pattern), .handler = std::move(handler) });
}

const ApiHandler* ApiRouter::match(ApiRequest& request) const {
	std::vector<std::string> segments = split(request.path);
	for (std::string& segment : segments) {
		std::string decoded;
		if (portus::percent_decode_strict(segment, decoded)) segment = std::move(decoded);
	}
	const std::string_view method = request.method == "HEAD" ? std::string_view("GET") : std::string_view(request.method);
	for (const Route& route : routes_) {
		if (route.method != method || route.segments.size() != segments.size()) continue;
		decltype(request.params) params;
		bool matched = true;
		for (std::size_t i = 0; i < segments.size() && matched; ++i) {
			if (!route.segments[i].starts_with(':')) {
				matched = route.segments[i] == segments[i];
			} else {
				matched = !segments[i].empty();
				params.emplace(route.segments[i].substr(1), segments[i]);
			}
		}
		if (!matched) continue;
		request.params = std::move(params);
		return &route.handler;
	}
	return nullptr;
}

}
