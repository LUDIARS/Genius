// Domain: external-supply
//@spec SPEC-GENIUS-NATIVE-FUZZ
//MCP のクライアントが標準入力に書く行
#include <mutex>
#include <sstream>

#include "client/genius_http_client.hpp"
#include "fuzz_support.hpp"
#include "mcp/genius_tools.hpp"
#include "mcp/stdio_server.hpp"
#include "mcp/tool_definitions.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	using namespace gn;
	std::mutex mutex;
	bool call_failed = false;
	const log::WarningSink diagnostics = [&](const std::string& message) {
		const std::scoped_lock lock(mutex);	//道具の呼び出しは別々のスレッドから診断を出す
		call_failed = call_failed || message.starts_with("[mcp] tool call failed");
	};
	const mcp::GeniusTools tools(
		client::GeniusHttpClient({ .base_url = "http://127.0.0.1:1", .fetch = fuzz::reply_with(R"({"cards":[],"tookMs":1})") }), diagnostics);
	std::istringstream in(fuzz::bytes_of(data, size));
	std::ostringstream out;
	mcp::run_stdio_server({ .name = "genius", .version = "0", .tools = mcp::tool_definitions(),
		.call = [&](const std::string& name, const json::Value* arguments) { return tools.call(name, arguments); }, .diagnostics = diagnostics }, in, out);
	fuzz::require(!call_failed, "a tool call does not end in an unexpected exception");
	const std::string output = out.str();
	for (std::string_view rest = output; !rest.empty();) {
		const auto message = fuzz::json_of(fuzz::take_line(rest));
		fuzz::require(message && message->find("jsonrpc") != nullptr && message->find("id") != nullptr, "every line is a JSON-RPC response");
	}
	return 0;
}
