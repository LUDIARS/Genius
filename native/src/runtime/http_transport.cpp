// Domain: service-runtime
#include "runtime/http_transport.hpp"

#include <array>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include <portus/event_loop.hpp>
#include <portus/http.hpp>

namespace gn::runtime {
namespace {

constexpr std::array<const char*, 7> METHODS = { "GET", "HEAD", "POST", "PUT", "PATCH", "DELETE", "OPTIONS" };
//いちばん深い経路は /api/clone/outcome-proposals/:id/decision の 5 区切り。それより 1 つ深い所までは ApiApp が 404 を返す
constexpr int MAX_DEPTH = 6;
//ApiApp の上限 (512 KiB) を超えた本文にも JSON の 413 を返せるように、受ける側は広めに取る
constexpr std::size_t MAX_RECEIVED_BODY_BYTES = 2 * api::MAX_API_BODY_BYTES;
//最後の応答が送り出されるまでの猶予
constexpr std::chrono::milliseconds FLUSH_GRACE{ 100 };

//経路の変数はクエリに混ざって届くので、使う側のクエリと重ならない名前にする
std::string segment_name(int index) { return "gn_path_segment_" + std::to_string(index); }

std::vector<std::string> patterns() {
	std::vector<std::string> out;
	std::string pattern;
	out.emplace_back("/");
	for (int i = 0; i < MAX_DEPTH; ++i) {
		pattern += "/{" + segment_name(i) + "}";
		out.push_back(pattern);
	}
	return out;
}

bool is_segment(const std::string& name) { return name.starts_with("gn_path_segment_"); }

api::ApiRequest to_api_request(const portus::RequestContext& context) {
	api::ApiRequest request;
	request.method = context.method;
	request.path = context.path;
	//本文のある要求では、Portus が本文の項目をクエリへ混ぜる。そちらの経路はクエリを使わないので渡さない
	if (context.body.empty()) {
		for (const portus::Json::Member& member : context.query.members()) {
			if (!is_segment(member.first) && member.second.is_string()) request.query.set(member.first, member.second.as_string());
		}
	}
	if (const std::string* origin = context.headers.find("origin")) request.origin = *origin;
	if (const std::string* type = context.headers.find("content-type")) request.content_type = *type;
	request.body = context.body;
	return request;
}

portus::Reply to_reply(api::ApiResponse response) {
	portus::HeaderList headers;
	for (auto& [name, value] : response.headers) headers.emplace_back(std::move(name), std::move(value));
	return { response.status, std::move(response.body), std::move(headers) };
}

}

struct HttpTransport::Impl {
	const api::ApiApp& app;
	std::mutex mutex;
	std::condition_variable idle;
	int in_flight = 0;
	bool draining = false;
	bool closed = false;
	portus::LoopThread loop;
	portus::HttpServer server;

	Impl(const api::ApiApp& app_, const HttpTransportOptions& options) : app(app_), server(loop.loop(), server_options(options)) {}

	portus::HttpServerOptions server_options(const HttpTransportOptions& options) {
		portus::HttpServerOptions out;
		for (const std::string& pattern : patterns()) {
			for (const char* method : METHODS) out.routes.emplace_back(method, pattern, [this](portus::RequestContext& context) { return handle(context); });
		}
		out.max_body_bytes = MAX_RECEIVED_BODY_BYTES;
		out.worker_threads = options.worker_threads;
		return out;
	}

	portus::Reply handle(const portus::RequestContext& context) {
		{
			const std::scoped_lock lock(mutex);
			if (draining) return to_reply(api::error_response("Server is shutting down", 503));
			++in_flight;
		}
		portus::Reply reply = to_reply(app.handle(to_api_request(context)));	//ApiApp::handle は投げない
		{
			const std::scoped_lock lock(mutex);
			--in_flight;
		}
		idle.notify_all();
		return reply;
	}

	void close() {
		{
			std::unique_lock lock(mutex);
			if (closed) return;
			closed = true;
			draining = true;
			idle.wait(lock, [this] { return in_flight == 0; });
		}
		std::this_thread::sleep_for(FLUSH_GRACE);
		server.close();
	}
};

HttpTransport::HttpTransport(const api::ApiApp& app, HttpTransportOptions options) : impl_(std::make_unique<Impl>(app, options)) {}
HttpTransport::~HttpTransport() { impl_->close(); }
int HttpTransport::listen(int port, const std::string& host) { return impl_->server.listen(port, host); }
void HttpTransport::close() { impl_->close(); }

}
