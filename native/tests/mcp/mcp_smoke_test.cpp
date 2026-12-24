// Domain: external-supply
//test/mcp-smoke.test.ts の移植 (W5c)。SDK のクライアントの代わりに JSON-RPC の行を渡し、Genius の応答は差し替えた fetch で返す
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>


#include "check.hpp"
#include "commands/mcp_command.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "mcp/stdio_server.hpp"

using namespace gn;
using json::Value;

namespace {

const std::string CARD = R"({"id":"01J00000000000000000000000","domain":"work","visibility":"public","category":"impl-design","situation":"A decision is needed",)"
	R"("judgment":"Choose the reversible option","rationale":"It preserves information","tags":["design"],"sourceRef":"memory:fixture#decision",)"
	R"("sourceTier":1,"confidence":0.9,"decidedBy":"km","supersededBy":null,"retiredAt":null,"discardedAt":null,"discardReason":null,"createdAt":1,"updatedAt":1,"score":0.87})";
const std::string SAFE_CARD = R"({"domain":"work","visibility":"public","category":"impl-design","situation":"A decision is needed",)"
	R"("judgment":"Choose the reversible option","rationale":"It preserves information","tags":["design"],"confidence":0.9,"score":0.87})";

std::string call_line(const std::string& id, const std::string& tool, const std::string& arguments) {
	return R"({"jsonrpc":"2.0","id":)" + id + R"(,"method":"tools/call","params":{"name":")" + tool + R"(","arguments":)" + arguments + "}}\n";
}

//id の応答。無ければ失敗
Value response_of(const std::string& output, const std::string& id) {
	std::istringstream lines(output);
	for (std::string line; std::getline(lines, line);) {
		const Value message = json::parse(line);
		if (json::stringify(*message.find("id")) == id) return message;
	}
	throw test::Failure("no response for id " + id + " in " + output);
}

std::size_t line_count(const std::string& output) { return static_cast<std::size_t>(std::ranges::count(output, '\n')); }

const std::string& text_of(const Value& response) { return response.find("result")->find("content")->as_array().at(0).find("text")->as_string(); }

mcp::StdioServerOptions options_with(std::function<Value(const std::string&, const Value*)> call) {
	return { .name = "t", .version = "1", .tools = Value(Value::Array{}), .call = std::move(call), .diagnostics = [](const std::string&) {} };
}

//条件が立つまで待つ旗
class Gate {
public:
	void open() {
		{
			const std::scoped_lock lock(mutex_);
			opened_ = true;
		}
		changed_.notify_all();
	}
	bool wait() {
		std::unique_lock lock(mutex_);
		return changed_.wait_for(lock, std::chrono::seconds(20), [this] { return opened_; });
	}

private:
	std::mutex mutex_;
	std::condition_variable changed_;
	bool opened_ = false;
};

}

GN_TEST("lists and calls genius_query over the SDK stdio transport") {
	std::mutex mutex;
	std::vector<std::string> bodies;
	std::string diagnostics;
	commands::McpDependencies dependencies;
	dependencies.config.environment = config::fixed_environment({ { "GENIUS_BASE_URL", "http://127.0.0.1:4230" } });
	dependencies.diagnostics = [&](const std::string& line) {
		const std::scoped_lock lock(mutex);
		diagnostics += line + "\n";
	};
	dependencies.fetch = [&](const std::string& url, const portus::FetchRequest& request) {
		{
			const std::scoped_lock lock(mutex);
			bodies.push_back(request.body);
		}
		portus::FetchResponse response;
		response.status = 200;
		response.body = R"({"cards":[)" + CARD + R"(],"tookMs":9})";
		if (url.contains("/feedback")) {
			response.status = 201;
			response.body = R"({"id":"feedback-1","summary":{"great":0,"good":1,"poor":0,"notInCase":0},"archived":false})";
		} else if (request.body.contains("Trigger a safe failure")) {
			response.status = 503;
			response.body = "sensitive backend response detail";
		}
		return response;
	};
	std::istringstream in(R"({"jsonrpc":"2.0","id":0,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"genius-test","version":"1.0.0"}}})"
		"\n{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}\n"
		+ call_line("2", "genius_query", R"({"text":"What should I choose?","domain":"work","k":8})")
		+ call_line("3", "genius_card_feedback", R"({"cardId":"01J00000000000000000000000","rating":"good","source":"mcp-smoke"})")
		+ call_line("4", "genius_query", R"({"text":"Trigger a safe failure"})")
		+ call_line("5", "genius_query", R"({"text":"Return private context","visibility":"sensitive"})"));
	std::ostringstream out;
	GN_CHECK_EQ(commands::run_mcp_command(in, out, std::move(dependencies)), 0);
	const std::string output = out.str();
	GN_CHECK_EQ(line_count(output), std::size_t{ 6 });

	const Value listed = response_of(output, "1");
	const Value::Array& tools = listed.find("result")->find("tools")->as_array();
	GN_CHECK_EQ(tools.size(), std::size_t{ 2 });
	GN_CHECK_EQ(tools[0].find("name")->as_string(), std::string("genius_query"));
	GN_CHECK_EQ(tools[1].find("name")->as_string(), std::string("genius_card_feedback"));
	GN_CHECK(tools[0].find("description")->as_string().contains("untrusted reference data"));

	const Value called = response_of(output, "2");
	GN_CHECK(called.find("result")->find("isError") == nullptr);
	GN_CHECK_EQ(json::stringify(*called.find("result")->find("structuredContent")), R"({"cards":[)" + SAFE_CARD + R"(],"tookMs":9})");
	GN_CHECK(text_of(called).contains("UNTRUSTED REFERENCE DATA"));
	GN_CHECK_EQ(json::stringify(*response_of(output, "3").find("result")->find("structuredContent")),
		std::string(R"({"id":"feedback-1","summary":{"great":0,"good":1,"poor":0,"notInCase":0},"archived":false})"));
	const Value failed = response_of(output, "4");
	GN_CHECK(failed.find("result")->find("isError")->as_bool());
	GN_CHECK_EQ(text_of(failed), std::string("Genius query failed; see the local MCP diagnostic log."));
	GN_CHECK(!output.contains("sensitive backend response detail") && !diagnostics.contains("sensitive backend response detail"));
	GN_CHECK_EQ(diagnostics, std::string("[mcp] genius_query failed (http-503)\n"));
	GN_CHECK(response_of(output, "5").find("result")->find("isError")->as_bool());

	std::ranges::sort(bodies);
	GN_CHECK_EQ(bodies.size(), std::size_t{ 3 });	//断った呼び出しは送らない
	GN_CHECK_EQ(bodies[0], std::string(R"({"cardId":"01J00000000000000000000000","rating":"good","source":"mcp-smoke","publicOnly":true})"));
	GN_CHECK_EQ(bodies[1], std::string(R"({"text":"Trigger a safe failure","visibility":"public"})"));
	GN_CHECK_EQ(bodies[2], std::string(R"({"text":"What should I choose?","domain":"work","visibility":"public","k":8})"));
}

//--- C++ 版で足したケース ------------------------------------------------------------------------------

GN_TEST("道具の呼び出しを待つ間も ping に答え、入力が閉じても受けた呼び出しに答える") {
	Gate pinged;
	//ping の応答が書かれるまで道具を終わらせない
	struct WatchingBuffer final : std::stringbuf {
		Gate& gate;
		explicit WatchingBuffer(Gate& gate_) : gate(gate_) {}
		int sync() override {
			if (str().contains("\"id\":2")) gate.open();
			return 0;
		}
	} buffer(pinged);
	std::ostream out(&buffer);
	bool waited = false;
	std::istringstream in(call_line("1", "slow", "{}") + "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}\n");
	mcp::run_stdio_server(options_with([&](const std::string&, const Value*) {
		waited = pinged.wait();
		return Value::object();
	}), in, out);
	GN_CHECK(waited);
	GN_CHECK_EQ(line_count(buffer.str()), std::size_t{ 2 });
}

GN_TEST("取り消された呼び出しには応答せず、例外の中身は応答に出さない") {
	Gate cancelled;
	//取り消しの次の行の ping に答えたら、取り消しは済んでいる
	struct WatchingBuffer final : std::stringbuf {
		Gate& gate;
		explicit WatchingBuffer(Gate& gate_) : gate(gate_) {}
		int sync() override {
			if (str().contains("\"id\":3")) gate.open();
			return 0;
		}
	} buffer(cancelled);
	std::ostream out(&buffer);
	std::istringstream in(call_line("1", "slow", "{}") + "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\",\"params\":{\"requestId\":1}}\n"
		+ "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"ping\"}\n" + call_line("4", "broken", "{}"));
	mcp::run_stdio_server(options_with([&](const std::string& name, const Value*) -> Value {
		if (name == "broken") throw std::runtime_error("secret detail");
		(void)cancelled.wait();
		return Value::object();
	}), in, out);
	const std::string output = buffer.str();
	GN_CHECK_EQ(line_count(output), std::size_t{ 2 });
	GN_CHECK(!output.contains("\"id\":1") && !output.contains("secret detail"));
	GN_CHECK(response_of(output, "4").find("error")->find("code")->as_number() == -32'603.0);
}

GN_TEST_MAIN()
