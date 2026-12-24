// Domain: service-runtime
//Portus の HttpServer を通した要求と応答 (偽の services の上。ソケットは本物)
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include <portus/net.hpp>

#include "api/fake_services.hpp"
#include "check.hpp"
#include "json/stringify.hpp"
#include "net/fetch.hpp"
#include "runtime/http_transport.hpp"

using namespace gn;

namespace {

struct Server {
	test::FakeApi& fake;
	api::ApiApp app;
	runtime::HttpTransport transport;
	int port;

	Server(test::FakeApi& fake_, api::ApiServices services)
		: fake(fake_), app(std::move(services)), transport(app, { .worker_threads = 4 }), port(transport.listen(0, "127.0.0.1")) {}
	explicit Server(test::FakeApi& fake_) : Server(fake_, fake_.services()) {}

	portus::FetchResponse send(const std::string& method, const std::string& target, const std::string& body = "",
		std::optional<std::pair<std::string, std::string>> header = {}) const {
		portus::FetchRequest request;
		request.method = method;
		request.body = body;
		request.headers.emplace_back("content-type", "application/json");
		if (header) request.headers.push_back(std::move(*header));
		return net::or_default({})("http://127.0.0.1:" + std::to_string(port) + target, request);
	}
	std::string last_call() const { return json::stringify(fake.calls.back()); }
};

std::string header_of(const portus::FetchResponse& response, std::string_view name) { return response.headers.get(name); }

}

GN_TEST("ソケット越しでも経路・クエリ・本文・状態コードが ApiApp と同じ") {
	test::FakeApi fake;
	Server server(fake);
	const auto health = server.send("GET", "/healthz");
	GN_CHECK_EQ(health.status, 200);
	GN_CHECK_EQ(health.body, std::string(R"({"ok":true})"));
	GN_CHECK_EQ(header_of(health, "content-type"), std::string("application/json"));
	GN_CHECK_EQ(header_of(health, "access-control-allow-origin"), std::string());

	GN_CHECK_EQ(server.send("GET", "/api/clone/cards?q=%E3%81%82+b&limit=3").status, 200);
	GN_CHECK(server.last_call().contains(R"("q":"あ b","limit":3)"));
	GN_CHECK_EQ(server.send("GET", "/api/clone/cards?unknown=1").status, 400);
	GN_CHECK_EQ(server.send("GET", "/api/clone/cards/a%2Fb").status, 200);
	GN_CHECK_EQ(server.send("POST", "/api/clone/categories", R"({"name":"a","description":"b"})").status, 201);
	GN_CHECK_EQ(server.last_call(), std::string(R"({"op":"categories.create","input":{"name":"a","description":"b"}})"));
	GN_CHECK_EQ(server.send("POST", "/api/clone/seat-proposals/x/decision", R"({"action":"reject","decidedBy":"km"})").status, 200);
	GN_CHECK_EQ(server.send("PATCH", "/api/clone/cards/plain", R"({"retired":true})").status, 200);
	GN_CHECK_EQ(server.send("PUT", "/api/clone/cards/missing/outcome",
		R"({"adoptedDecision":"a","actualResult":"b","verdict":"match","recordedBy":"km"})").status, 404);
	GN_CHECK_EQ(server.send("DELETE", "/api/clone/cards/plain").status, 404);
	for (const char* path : { "/", "/nothing", "/api/clone/cards/", "/a/b/c/d/e/f" }) {
		const auto missing = server.send("GET", path);
		GN_CHECK_EQ(missing.status, 404);
		GN_CHECK_EQ(missing.body, std::string(R"({"error":"Not found"})"));
	}
}

GN_TEST("別の Origin・大きすぎる本文を JSON の応答で断る") {
	test::FakeApi fake;
	Server server(fake);
	const auto origin = server.send("GET", "/api/clone/cards", "", std::pair<std::string, std::string>("origin", "https://evil.example"));
	GN_CHECK_EQ(origin.status, 403);
	GN_CHECK_EQ(origin.body, std::string(R"({"error":"Cross-origin requests are not allowed"})"));
	const auto large = server.send("POST", "/api/clone/query", R"({"text":")" + std::string(api::MAX_API_BODY_BYTES, 'x') + "\"}");
	GN_CHECK_EQ(large.status, 413);
	GN_CHECK_EQ(large.body, std::string(R"({"error":"Request body is too large"})"));
	GN_CHECK(fake.calls.empty());
}

GN_TEST("閉じるときは、受けた要求の応答が返り終わるのを待ち、その間の新しい要求は 503 で断る") {
	std::mutex mutex;
	std::condition_variable changed;
	bool entered = false;
	bool release = false;
	test::FakeApi slow;
	api::ApiServices services = slow.services();
	services.stats.get = [&] {
		std::unique_lock lock(mutex);
		entered = true;
		changed.notify_all();
		changed.wait(lock, [&] { return release; });
		return stats::CloneStats{};
	};
	Server server(slow, std::move(services));
	int slow_status = 0;
	std::jthread client([&] { slow_status = server.send("GET", "/api/clone/stats").status; });
	{
		std::unique_lock lock(mutex);
		GN_CHECK(changed.wait_for(lock, std::chrono::seconds{ 10 }, [&] { return entered; }));
	}
	std::atomic<bool> closed{ false };
	std::jthread closer([&] {
		server.transport.close();
		closed = true;
	});
	int refused = 0;
	for (int i = 0; i < 200 && refused != 503; ++i) {
		refused = server.send("GET", "/healthz").status;
		std::this_thread::sleep_for(std::chrono::milliseconds{ 5 });
	}
	const bool closed_early = closed.load();
	{
		const std::scoped_lock lock(mutex);
		release = true;
	}
	changed.notify_all();
	client.join();
	closer.join();
	GN_CHECK_EQ(refused, 503);
	GN_CHECK(!closed_early);
	GN_CHECK_EQ(slow_status, 200);
	GN_CHECK_THROWS(server.send("GET", "/healthz"));	//もう待ち受けていない
}

GN_TEST_MAIN()
