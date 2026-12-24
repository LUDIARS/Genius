// Domain: external-supply
#include "mcp/stdio_server.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "api/input_reader.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "text/utf8_decode.hpp"

namespace gn::mcp {
namespace {

using json::Value;

//新しい順。クライアントの言う版を知らなければ、いちばん新しいものを返す
constexpr std::array<std::string_view, 5> PROTOCOL_VERSIONS = { "2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05", "2024-10-07" };
constexpr int METHOD_NOT_FOUND = -32'601;
constexpr int INTERNAL_ERROR = -32'603;

//応答の key の並びは SDK と同じ (result・jsonrpc・id / jsonrpc・id・error)
Value result_message(const Value& id, Value result) {
	Value message = Value::object();
	message.set("result", std::move(result));
	message.set("jsonrpc", "2.0");
	message.set("id", id);
	return message;
}

Value error_message(const Value& id, int code, const std::string& text) {
	Value error = Value::object();
	error.set("code", code);
	error.set("message", text);
	Value message = Value::object();
	message.set("jsonrpc", "2.0");
	message.set("id", id);
	message.set("error", std::move(error));
	return message;
}

//JSON-RPC の id は文字列か整数
bool is_request_id(const Value& id) { return id.is_string() || (id.is_number() && std::isfinite(id.as_number()) && std::trunc(id.as_number()) == id.as_number()); }

Value initialize_result(const StdioServerOptions& options, const std::string& requested) {
	const bool known = std::ranges::find(PROTOCOL_VERSIONS, requested) != PROTOCOL_VERSIONS.end();
	Value changed = Value::object();
	changed.set("listChanged", true);
	Value capabilities = Value::object();
	capabilities.set("tools", std::move(changed));
	Value info = Value::object();
	info.set("name", options.name);
	info.set("version", options.version);
	Value result = Value::object();
	result.set("protocolVersion", known ? requested : std::string(PROTOCOL_VERSIONS.front()));
	result.set("capabilities", std::move(capabilities));
	result.set("serverInfo", std::move(info));
	return result;
}

class StdioServer {
public:
	StdioServer(const StdioServerOptions& options, std::ostream& out)
		: options_(options), out_(out), diagnostics_(options.diagnostics ? options.diagnostics : log::stderr_warning_sink()) {
		for (std::size_t i = 0; i < MAX_PARALLEL_CALLS; ++i) workers_.emplace_back([this] { work(); });
	}
	~StdioServer() { finish(); }
	StdioServer(const StdioServer&) = delete;
	StdioServer& operator=(const StdioServer&) = delete;

	void receive(const std::string& line) {
		Value message;
		try {
			message = json::parse(text::decode_utf8_lossy(line));
		} catch (const json::ParseError&) {
			return diagnostics_("[mcp] ignored a line that is not JSON");
		}
		const Value* version = message.find("jsonrpc");
		const Value* method = message.find("method");
		if (version == nullptr || *version != Value("2.0") || method == nullptr || !method->is_string()) {
			//こちらから要求は送らないので、応答 (method の無いもの) も読み飛ばす
			return diagnostics_("[mcp] ignored a message that is not a JSON-RPC request");
		}
		const Value* id = message.find("id");
		if (id == nullptr) return notify(method->as_string(), message.find("params"));
		if (!is_request_id(*id)) return diagnostics_("[mcp] ignored a request with an invalid id");
		dispatch(*id, method->as_string(), message.find("params"));
	}

	//受けた呼び出しに答え終わるのを待つ
	void finish() {
		{
			const std::scoped_lock lock(mutex_);
			closing_ = true;
		}
		wake_.notify_all();
		for (std::thread& worker : workers_) worker.join();
		workers_.clear();
	}

private:
	struct Call {
		Value id;
		std::string name;
		std::optional<Value> arguments;
	};

	void dispatch(const Value& id, const std::string& method, const Value* params) {
		if (method == "ping") return send(result_message(id, Value::object()));
		if (method == "tools/list") {
			Value result = Value::object();
			result.set("tools", options_.tools);
			return send(result_message(id, std::move(result)));
		}
		if (method != "initialize" && method != "tools/call") return send(error_message(id, METHOD_NOT_FOUND, "Method not found"));

		api::InputReader reader("params");
		const Value none = Value::object();
		const Value& fields = params == nullptr ? none : *params;
		if (method == "initialize") {
			reader.at("params.protocolVersion");
			const auto requested = reader.string(fields.find("protocolVersion"));
			for (const char* key : { "capabilities", "clientInfo" }) {
				reader.at(std::string("params.") + key);
				if (const Value* value = fields.find(key)) reader.object(*value);
				else reader.fail("Invalid input: expected object, received undefined");
			}
			if (reader.failed()) return send(error_message(id, INTERNAL_ERROR, reader.joined()));
			return send(result_message(id, initialize_result(options_, *requested)));
		}
		reader.at("params.name");
		const auto name = reader.string(fields.find("name"));
		const Value* arguments = fields.find("arguments");
		if (arguments != nullptr) {
			reader.at("params.arguments");
			reader.object(*arguments);
		}
		if (reader.failed()) return send(error_message(id, INTERNAL_ERROR, reader.joined()));
		{
			const std::scoped_lock lock(mutex_);
			queue_.push_back({ .id = id, .name = *name, .arguments = arguments == nullptr ? std::nullopt : std::optional(*arguments) });
			active_.push_back(id);
		}
		wake_.notify_one();
	}

	void notify(const std::string& method, const Value* params) {
		if (method != "notifications/cancelled" || params == nullptr) return;
		const Value* id = params->find("requestId");
		if (id == nullptr) return;
		const std::scoped_lock lock(mutex_);
		std::erase(active_, *id);	//終わったときに active でなければ応答しない
	}

	void work() {
		for (;;) {
			Call call;
			{
				std::unique_lock lock(mutex_);
				wake_.wait(lock, [this] { return closing_ || !queue_.empty(); });
				if (queue_.empty()) return;
				call = std::move(queue_.front());
				queue_.pop_front();
				if (std::ranges::find(active_, call.id) == active_.end()) continue;	//始める前に取り消された
			}
			Value message;
			try {
				message = result_message(call.id, options_.call(call.name, call.arguments ? &*call.arguments : nullptr));
			} catch (const std::exception& error) {
				message = error_message(call.id, INTERNAL_ERROR, "Internal error");
				diagnostics_(std::string("[mcp] tool call failed: ") + error.what());
			}
			{
				const std::scoped_lock lock(mutex_);
				const auto found = std::ranges::find(active_, call.id);
				if (found == active_.end()) continue;
				active_.erase(found);
			}
			send(message);
		}
	}

	void send(const Value& message) {
		const std::string line = json::stringify(message) + "\n";
		const std::scoped_lock lock(output_mutex_);
		out_ << line << std::flush;
	}

	const StdioServerOptions& options_;
	std::ostream& out_;
	log::WarningSink diagnostics_;
	std::mutex output_mutex_;
	std::mutex mutex_;	//以下を守る
	std::condition_variable wake_;
	std::deque<Call> queue_;
	std::vector<Value> active_;	//応答を待たれている呼び出しの id
	bool closing_ = false;
	std::vector<std::thread> workers_;
};

}

void run_stdio_server(const StdioServerOptions& options, std::istream& in, std::ostream& out) {
	StdioServer server(options, out);
	std::string line;
	while (std::getline(in, line)) {
		if (line.ends_with('\r')) line.pop_back();
		if (!line.empty()) server.receive(line);
	}
	server.finish();
}

}
