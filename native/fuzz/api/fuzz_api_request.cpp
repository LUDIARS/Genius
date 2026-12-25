// Domain: http-api
//@spec SPEC-GENIUS-NATIVE-FUZZ
//HTTP の要求 1 件。1 行目は「メソッド パス?クエリ」、2 行目は Origin、3 行目は Content-Type (空なら無し)、残りは本文
#include <stdexcept>
#include <vector>

#include "api/app.hpp"
#include "api/fake_services.hpp"
#include "fuzz_support.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	const std::string input = fuzz::bytes_of(data, size);
	std::string_view rest = input;
	const std::string_view request_line = fuzz::take_line(rest);
	const std::string_view origin = fuzz::take_line(rest);
	const std::string_view content_type = fuzz::take_line(rest);
	const std::size_t space = request_line.find(' ');
	const std::string_view target = space == std::string_view::npos ? std::string_view() : request_line.substr(space + 1);
	const std::size_t question = target.find('?');

	api::ApiRequest request;
	request.method = std::string(request_line.substr(0, space));
	request.path = std::string(target.substr(0, question));
	if (question != std::string_view::npos) request.query = api::parse_query(target.substr(question + 1));
	if (!origin.empty()) request.origin = std::string(origin);
	if (!content_type.empty()) request.content_type = std::string(content_type);
	request.body = std::string(rest);

	test::FakeApi fake;
	std::vector<std::string> warnings;
	const api::ApiApp app(fake.services(), { .warning_sink = [&](const std::string& message) { warnings.push_back(message); } });
	const api::ApiResponse response = app.handle(std::move(request));
	fuzz::require(response.status >= 200 && response.status < 600, "the status is an HTTP status");
	fuzz::require(response.body.empty() || fuzz::json_of(response.body), "the body is JSON");
	//500 になってよいのは、偽の service が id "broken" でわざと投げる例外だけ
	for (const std::string& warning : warnings) {
		fuzz::require(warning == "[api-error] database is locked: secret detail", "a request does not end in an unexpected exception");
	}
	return 0;
}
