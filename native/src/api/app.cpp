// Domain: http-api
#include "api/app.hpp"

#include <algorithm>
#include <exception>
#include <memory>
#include <utility>

#include "api/input_reader.hpp"
#include "api/routes/routes.hpp"
#include "config/loopback_url.hpp"
#include "text/js_string.hpp"

namespace gn::api {
namespace {

//本文を変える要求。form から preflight なしで送れる Content-Type を断つために JSON を求める
bool requires_json(const std::string& method) { return method == "POST" || method == "PATCH" || method == "PUT"; }

bool is_json_content_type(const std::string& value) {
	std::string media_type = text::js_trim(value.substr(0, value.find(';')));
	std::ranges::transform(media_type, media_type.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
	return media_type == "application/json";
}

}

ApiApp::ApiApp(ApiServices services, ApiAppOptions options) : options_(std::move(options)) {
	if (!options_.warning_sink) options_.warning_sink = log::stderr_warning_sink();
	const auto shared = std::make_shared<const ApiServices>(std::move(services));
	register_health_routes(router_, shared);
	register_query_routes(router_, shared);
	register_card_routes(router_, shared);
	register_feedback_routes(router_, shared);
	register_outcome_routes(router_, shared);
	register_outcome_proposal_routes(router_, shared);
	register_seat_routes(router_, shared);
	register_category_routes(router_, shared);
	register_ingest_routes(router_, shared);
	register_stats_routes(router_, shared);
	register_question_routes(router_, shared);
}

ApiResponse ApiApp::handle(ApiRequest request) const {
	ApiResponse response;
	try {
		response = guarded(request);
	} catch (const ApiInputError& error) {
		response = error_response(error.what(), 400);
	} catch (const ApiBusyError& error) {
		response = error_response(error.what(), 503);
	} catch (const std::exception& error) {
		options_.warning_sink(std::string("[api-error] ") + error.what());
		response = error_response("Internal server error", 500);
	} catch (...) {
		options_.warning_sink("[api-error] unknown exception");
		response = error_response("Internal server error", 500);
	}
	if (request.method == "HEAD") response.body.clear();
	return response;
}

ApiResponse ApiApp::guarded(ApiRequest& request) const {
	//@implements SPEC-GENIUS-HTTP-ORIGIN-BOUNDARY
	if (request.origin && !config::is_loopback_origin(*request.origin)
		&& std::ranges::find(options_.allowed_origins, *request.origin) == options_.allowed_origins.end()) {
		return error_response("Cross-origin requests are not allowed", 403);
	}
	if (requires_json(request.method) && !(request.content_type && is_json_content_type(*request.content_type))) {
		return error_response("Content-Type: application/json is required", 415);
	}
	if (request.body.size() > MAX_API_BODY_BYTES) return error_response("Request body is too large", 413);
	const ApiHandler* handler = router_.match(request);
	if (handler == nullptr) return error_response("Not found", 404);
	return (*handler)(request);
}

}
