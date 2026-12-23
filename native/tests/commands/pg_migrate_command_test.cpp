//genius migrate --postgres (gn::commands::run_pg_migrate_command) を本物の PostgreSQL で確かめる
#include <cstdlib>
#include <sstream>
#include <string>

#include "check.hpp"
#include "commands/pg_migrate_command.hpp"
#include "pg_test_database.hpp"

namespace {

void set_database_url(const std::string& value) {
#ifdef _WIN32
	_putenv_s(gn::pg::DATABASE_URL_ENV, value.c_str());
#else
	if (value.empty()) {
		unsetenv(gn::pg::DATABASE_URL_ENV);
	} else {
		setenv(gn::pg::DATABASE_URL_ENV, value.c_str(), 1);
	}
#endif
}

}

GN_TEST("applies migrations to GENIUS_DATABASE_URL and prints them as one JSON line without the URL") {
	gn::test::TestSchema schema;
	set_database_url(schema.url());
	std::ostringstream out;
	std::ostringstream err;
	GN_CHECK_EQ(gn::commands::run_pg_migrate_command(out, err), 0);
	GN_CHECK_EQ(out.str(), std::string("{\"database\":\"postgresql\",\"appliedMigrations\":[13,14,15,16,17,18]}\n"));
	GN_CHECK_EQ(err.str(), std::string());

	std::ostringstream again;
	GN_CHECK_EQ(gn::commands::run_pg_migrate_command(again, err), 0);
	GN_CHECK_EQ(again.str(), std::string("{\"database\":\"postgresql\",\"appliedMigrations\":[]}\n"));
	set_database_url("");
}

GN_TEST("fails with a reason and prints nothing on stdout when GENIUS_DATABASE_URL is not set") {
	set_database_url("");
	std::ostringstream out;
	std::ostringstream err;
	GN_CHECK_EQ(gn::commands::run_pg_migrate_command(out, err), 1);
	GN_CHECK_EQ(out.str(), std::string());
	GN_CHECK(err.str().starts_with("Genius migration failed: GENIUS_DATABASE_URL is not set"));
}

GN_TEST("a server that refuses the connection is a failure, never an empty success") {
	set_database_url("postgres://genius:pw@127.0.0.1:1/none?connect_timeout=2");
	std::ostringstream out;
	std::ostringstream err;
	GN_CHECK_EQ(gn::commands::run_pg_migrate_command(out, err), 1);
	GN_CHECK_EQ(out.str(), std::string());
	GN_CHECK(err.str().find("pw@") == std::string::npos);
	set_database_url("");
}

GN_TEST_MAIN()
