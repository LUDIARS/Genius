// Domain: persistence-schema
#pragma once
//GENIUS_DATABASE_URL をテストの間だけ差し替える
#include <cstdlib>
#include <string>

#include "pg/pool.hpp"

namespace gn::test {

inline void set_database_url(const std::string& value) {
#ifdef _WIN32
	_putenv_s(pg::DATABASE_URL_ENV, value.c_str());
#else
	if (value.empty()) unsetenv(pg::DATABASE_URL_ENV);
	else setenv(pg::DATABASE_URL_ENV, value.c_str(), 1);
#endif
}

struct DatabaseUrl {
	explicit DatabaseUrl(const std::string& value) { set_database_url(value); }
	~DatabaseUrl() { set_database_url(""); }
	DatabaseUrl(const DatabaseUrl&) = delete;
	DatabaseUrl& operator=(const DatabaseUrl&) = delete;
};

}
