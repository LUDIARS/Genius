// Domain: external-supply
//MCP の Node 版との突き合わせ (native/tests/tools/mcp-compat.ts が書いた行と応答)
//  同じ行を渡し、id ごとに応答の行の綴りを比べる。Genius へ送った要求も比べる
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>

#include "check.hpp"
#include "commands/mcp_command.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"

using namespace gn;
using json::Value;

namespace {

Value expectations() {
	const char* path = std::getenv("GN_MCP_COMPAT_JSON");
	if (path == nullptr) throw test::Failure("GN_MCP_COMPAT_JSON is not set");
	std::ifstream file(path, std::ios::binary);
	if (!file) throw test::Failure(std::string("cannot open ") + path);
	std::ostringstream text;
	text << file.rdbuf();
	return json::parse(text.str());
}

std::map<std::string, std::string> by_id(const std::vector<std::string>& lines) {
	std::map<std::string, std::string> out;
	for (const std::string& line : lines) {
		const Value message = json::parse(line);
		const auto [at, added] = out.emplace(json::stringify(*message.find("id")), line);
		if (!added) throw test::Failure("two responses for id " + at->first);
	}
	return out;
}

//zod の例外の文面 (JSON の配列) は比べない。そこまでの綴りは同じ
std::string without_zod(const std::string& line) {
	const std::size_t at = line.find(R"([\n  {)");
	return at == std::string::npos ? line : line.substr(0, at);
}

}

GN_TEST("応答の行と Genius への要求が Node 版と同じ") {
	const Value expected = expectations();
	std::string input;
	for (const Value& line : expected.find("lines")->as_array()) input += line.as_string() + "\n";
	input += "{\"jsonrpc\":\"2.0\",\"id\":\"last\",\"method\":\"ping\"}\n";
	std::istringstream in(input);
	std::ostringstream out;
	std::mutex mutex;
	std::vector<std::string> requests;
	std::vector<std::string> diagnostics;
	commands::McpDependencies dependencies;
	dependencies.config.environment = config::fixed_environment({ { "GENIUS_BASE_URL", "http://127.0.0.1:4230" } });
	dependencies.diagnostics = [&](const std::string& line) {
		const std::scoped_lock lock(mutex);
		diagnostics.push_back(line);
	};
	dependencies.fetch = [&](const std::string& url, const portus::FetchRequest& request) {
		{
			const std::scoped_lock lock(mutex);
			requests.push_back(request.body + " " + url);
		}
		portus::FetchResponse response;
		for (const Value& reply : expected.find("replies")->as_array()) {
			if (!request.body.contains(reply.find("match")->as_string())) continue;
			response.status = static_cast<int>(reply.find("status")->as_number());
			response.body = reply.find("body")->as_string();
			break;
		}
		return response;
	};
	GN_CHECK_EQ(commands::run_mcp_command(in, out, std::move(dependencies)), 0);

	std::vector<std::string> node_lines;
	for (const Value& line : expected.find("responses")->as_array()) node_lines.push_back(line.as_string());
	std::vector<std::string> cpp_lines;
	std::istringstream written(out.str());
	for (std::string line; std::getline(written, line);) cpp_lines.push_back(line);
	const auto node = by_id(node_lines);
	const auto cpp = by_id(cpp_lines);
	int failures = 0;
	for (const auto& [id, line] : node) {
		const auto found = cpp.find(id);
		const std::string actual = found == cpp.end() ? "(no response)" : found->second;
		const std::string wanted = without_zod(line);
		if (wanted == line ? actual == line : actual.starts_with(wanted) && actual.size() > wanted.size()) continue;
		++failures;
		std::cerr << "id " << id << "\n  node: " << line.substr(0, 3'000) << "\n  c++:  " << actual.substr(0, 3'000) << "\n";
	}
	GN_CHECK_EQ(failures, 0);
	GN_CHECK_EQ(cpp.size(), node.size());
	GN_CHECK(node.size() > 30);

	std::vector<std::string> node_requests;
	for (const Value& request : expected.find("requests")->as_array()) node_requests.push_back(request.find("body")->as_string() + " " + request.find("url")->as_string());
	std::ranges::sort(node_requests);
	std::ranges::sort(requests);
	GN_CHECK(requests == node_requests);
	//失敗の中身は診断にも出さない
	for (const char* line : { "[mcp] genius_query failed (http-503)", "[mcp] genius_query failed (request-failed)", "[mcp] genius_card_feedback failed (http-404)" }) {
		GN_CHECK(std::ranges::find(diagnostics, line) != diagnostics.end());
	}
	for (const std::string& line : diagnostics) GN_CHECK(!line.contains("sensitive backend"));
}

GN_TEST_MAIN()
