// Domain: service-runtime
//test/runtime/shutdown-resources.test.ts の移植
#include <stdexcept>
#include <string>
#include <vector>

#include "check.hpp"
#include "runtime/shutdown_resources.hpp"

using namespace gn;

GN_TEST("always closes the runtime when server closure fails") {
	bool runtime_closed = false;
	GN_CHECK_THROWS_WITH(runtime::close_server_and_runtime([] { throw std::runtime_error("server close failed"); }, [&] { runtime_closed = true; }),
		std::runtime_error, "server close failed");
	GN_CHECK(runtime_closed);
}

GN_TEST("preserves both failures when server and runtime closure fail") {
	const auto close = [] {
		runtime::close_server_and_runtime([] { throw std::runtime_error("server close failed"); }, [] { throw std::runtime_error("runtime close failed"); });
	};
	GN_CHECK_THROWS_WITH(close(), std::runtime_error, "Server and Genius runtime shutdown both failed: server close failed; runtime close failed");
}

//C++ 版で足したケース
GN_TEST("サーバを先に、runtime を後に閉じる") {
	std::vector<std::string> order;
	runtime::close_server_and_runtime([&] { order.emplace_back("server"); }, [&] { order.emplace_back("runtime"); });
	GN_CHECK_EQ(order.size(), std::size_t{ 2 });
	GN_CHECK_EQ(order[0], std::string("server"));
}

GN_TEST_MAIN()
