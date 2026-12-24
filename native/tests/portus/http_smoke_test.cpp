// Domain: service-runtime
//Portus (HTTP サーバ・ルータ・クライアント) が Genius のビルドで使えること。
//127.0.0.1 の空きポートに /healthz だけのサーバを立て、portus::fetch で叩く。W5 で本物の経路に置き換える
#include <string>
#include <thread>

#include "../check.hpp"
#include "portus/http.hpp"
#include "portus/net.hpp"

namespace {

//テストの終わりにループを止めてスレッドを回収する (例外で抜けても)
class RunningServer {
public:
	RunningServer() {
		portus::HttpServerOptions options;
		options.allowed_hosts = { "127.0.0.1" };
		options.routes = {
			{ "GET", "/healthz", [](portus::RequestContext&) -> portus::Reply {
				return portus::Json::object({ { "status", "ok" } });
			} },
		};
		server_ = std::make_unique<portus::HttpServer>(loop_, std::move(options));
		port_ = server_->listen(0, "127.0.0.1");
		thread_ = std::thread([this] { loop_.run(); });
	}
	~RunningServer() {
		loop_.stop();
		thread_.join();
	}
	RunningServer(const RunningServer&) = delete;
	RunningServer& operator=(const RunningServer&) = delete;

	std::string url(const std::string& path) const { return "http://127.0.0.1:" + std::to_string(port_) + path; }

private:
	portus::EventLoop loop_;
	std::unique_ptr<portus::HttpServer> server_;
	int port_ = 0;
	std::thread thread_;
};

}

GN_TEST("serves a routed JSON endpoint on loopback") {
	RunningServer server;
	portus::FetchRequest request;
	request.timeout_ms = 5000;
	const auto response = portus::fetch(server.url("/healthz"), request);
	GN_CHECK_EQ(response.status, 200);
	GN_CHECK_EQ(portus::Json::parse(response.body).at("status").as_string(), std::string("ok"));
}

GN_TEST("answers 404 for a path that is not in the route table") {
	RunningServer server;
	portus::FetchRequest request;
	request.timeout_ms = 5000;
	const auto response = portus::fetch(server.url("/ui/"), request);
	GN_CHECK_EQ(response.status, 404);
}

GN_TEST_MAIN()
