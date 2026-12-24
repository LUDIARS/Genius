// Domain: persistence-schema
//gn::pg のプールの作り方 (DB に繋がない部分): URL の検査と GENIUS_DATABASE_URL が無いときの fail-fast
#include <cstdlib>
#include <string>

#include "check.hpp"
#include "config/errors.hpp"
#include "pg/pool.hpp"

namespace {

void unset_database_url() {
#ifdef _WIN32
	_putenv_s(gn::pg::DATABASE_URL_ENV, "");
#else
	unsetenv(gn::pg::DATABASE_URL_ENV);
#endif
}

}

GN_TEST("rejects a URL that is not a PostgreSQL URI") {
	GN_CHECK_THROWS_WITH(gn::pg::make_pool("mysql://localhost/genius"), std::invalid_argument, "GENIUS_DATABASE_URL");
	GN_CHECK_THROWS_WITH(gn::pg::make_pool("host=localhost dbname=genius"), std::invalid_argument, "postgres://");
	GN_CHECK_THROWS_WITH(gn::pg::make_pool(""), std::invalid_argument, "GENIUS_DATABASE_URL");
}

GN_TEST("accepts both postgres:// and postgresql:// without connecting") {
	//作るだけでは繋がない (最初の acquire で繋ぐ)
	GN_CHECK(gn::pg::make_pool("postgres://127.0.0.1:1/none") != nullptr);
	GN_CHECK(gn::pg::make_pool("postgresql://127.0.0.1:1/none") != nullptr);
}

GN_TEST("rejects a URL with NUL, an oversized URL and a zero capacity") {
	GN_CHECK_THROWS(gn::pg::make_pool(std::string("postgres://a\0b", 14)));
	GN_CHECK_THROWS(gn::pg::make_pool("postgres://" + std::string(17 * 1024, 'a')));
	GN_CHECK_THROWS_WITH(gn::pg::make_pool("postgres://127.0.0.1/x", { .capacity = 0 }), std::invalid_argument, "capacity");
}

GN_TEST("rejects a URL that libpq cannot parse, without echoing it") {
	try {
		(void)gn::pg::make_pool("postgres://user:hunter2@host/db?bogus_option=1");
		throw gn::test::Failure("expected invalid_argument");
	} catch (const std::invalid_argument& error) {
		GN_CHECK(std::string(error.what()).find("hunter2") == std::string::npos);
		GN_CHECK(std::string(error.what()).find("could not be parsed") != std::string::npos);
	}
}

GN_TEST("fails fast with ConfigError when GENIUS_DATABASE_URL is not set") {
	unset_database_url();
	GN_CHECK_THROWS_WITH(gn::pg::make_pool_from_environment(), gn::config::ConfigError, "GENIUS_DATABASE_URL is not set");
}

GN_TEST("an unreachable server surfaces as a disconnect or timeout, not as an empty pool") {
	auto pool = gn::pg::make_pool("postgres://127.0.0.1:1/none", { .capacity = 1, .acquire_timeout = std::chrono::seconds{ 2 } });
	GN_CHECK_THROWS(pool->acquire(std::chrono::steady_clock::now() + std::chrono::seconds{ 2 }));
}

GN_TEST_MAIN()
