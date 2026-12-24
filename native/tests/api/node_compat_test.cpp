// Domain: http-api
//HTTP の経路の Node 版との突き合わせ (native/tests/tools/api-compat.ts が書いた要求と結果)
//  同じ偽の services を ApiApp に入れ、status・本文 (綴りまで)・services が受けた入力を比べる
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

#include "api/app.hpp"
#include "api/fake_services.hpp"
#include "check.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"

using namespace gn;
using json::Value;

namespace {

Value expectations() {
	const char* path = std::getenv("GN_API_COMPAT_JSON");
	if (path == nullptr) throw test::Failure("GN_API_COMPAT_JSON is not set");
	std::ifstream file(path, std::ios::binary);
	if (!file) throw test::Failure(std::string("cannot open ") + path);
	std::ostringstream text;
	text << file.rdbuf();
	return json::parse(text.str());
}

std::optional<std::string> header(const Value& item, const char* key) {
	const Value* value = item.find(key);
	if (value == nullptr || value->is_null()) return std::nullopt;
	return value->as_string();
}

//key の並びに依らない比べ方
bool same(const Value& left, const Value& right) {
	if (left.is_object() && right.is_object()) {
		if (left.members().size() != right.members().size()) return false;
		for (const json::Member& member : left.members()) {
			const Value* other = right.find(member.key);
			if (other == nullptr || !same(member.value, *other)) return false;
		}
		return true;
	}
	if (left.is_array() && right.is_array()) {
		if (left.as_array().size() != right.as_array().size()) return false;
		for (std::size_t i = 0; i < left.as_array().size(); ++i) {
			if (!same(left.as_array()[i], right.as_array()[i])) return false;
		}
		return true;
	}
	return json::stringify(left) == json::stringify(right);
}

}

GN_TEST("HTTP の応答と services への入力が Node 版と同じ") {
	const Value expected = expectations();
	test::FakeApi fake;
	api::ApiAppOptions options;
	options.allowed_origins.emplace_back("https://allowed.example");
	std::vector<std::string> warnings;
	options.warning_sink = [&warnings](const std::string& message) { warnings.push_back(message); };
	const api::ApiApp app(fake.services(), std::move(options));
	int failures = 0;
	std::size_t internal_errors = 0;
	const auto& cases = expected.find("cases")->as_array();
	for (const Value& item : cases) {
		api::ApiRequest request;
		request.method = item.find("method")->as_string();
		request.path = item.find("path")->as_string();
		request.query = api::parse_query(item.find("query")->as_string());
		request.origin = header(*item.find("headers"), "origin");
		request.content_type = header(item, "sentContentType");
		request.body = header(item, "body").value_or("");
		if (const Value* padding = item.find("padding")) request.body.append(static_cast<std::size_t>(padding->as_number()), ' ');
		fake.calls.clear();
		fake.ready = item.find("notReady") == nullptr;
		const api::ApiResponse response = app.handle(std::move(request));
		const Value calls(fake.calls);
		if (response.status == 500) ++internal_errors;
		if (response.status == static_cast<int>(item.find("status")->as_number()) && response.body == item.find("response")->as_string()
			&& same(calls, *item.find("calls"))) continue;
		++failures;
		std::cerr << item.find("method")->as_string() << " " << item.find("url")->as_string() << " " << header(item, "body").value_or("").substr(0, 200)
			<< "\n  node: " << item.find("status")->as_number() << " " << item.find("response")->as_string().substr(0, 400) << " "
			<< json::stringify(*item.find("calls")).substr(0, 300) << "\n  c++:  " << response.status << " " << response.body.substr(0, 400) << " "
			<< json::stringify(calls).substr(0, 300) << "\n";
	}
	GN_CHECK(cases.size() > 300);
	GN_CHECK_EQ(failures, 0);
	//想定外の例外は警告の口にだけ出て、応答には入らない
	GN_CHECK_EQ(warnings.size(), internal_errors);
}

GN_TEST_MAIN()
