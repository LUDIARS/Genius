// Domain: persistence-schema
#pragma once
//PostgreSQL に繋ぐテストの枠。GN_TEST_DATABASE_URL のサーバに使い捨てのスキーマを作り、テストの間だけ使う
//  - URL が無ければ 77 で終わる (ctest の SKIP_RETURN_CODE。合格とは数えず「飛ばした」と出る)
//  - GN_REQUIRE_TEST_DATABASE=1 なら URL が無いことを失敗にする (CI で黙って飛ばさないため)
//  - pgvector の型は public に置く (CREATE EXTENSION を先に済ませておく)。スキーマの search_path は "<使い捨て>,public"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <random>
#include <string>

#include "pg/pool.hpp"
#include "pg/session.hpp"

namespace gn::test {

inline std::string test_database_url_or_exit() {
	const char* url = std::getenv("GN_TEST_DATABASE_URL");
	if (url != nullptr && *url != '\0') return url;
	const char* required = std::getenv("GN_REQUIRE_TEST_DATABASE");
	if (required != nullptr && std::string(required) == "1") {
		std::cout << "FAIL GN_TEST_DATABASE_URL is not set but GN_REQUIRE_TEST_DATABASE=1\n";
		std::exit(1);
	}
	std::cout << "skip GN_TEST_DATABASE_URL is not set\n";
	std::exit(77);
}

class TestSchema {
public:
	TestSchema() : admin_url_(test_database_url_or_exit()) {
		std::random_device device;
		std::uniform_int_distribution<unsigned> digit(0, 15);
		schema_ = "gn_test_";
		for (int i = 0; i < 16; ++i) schema_ += "0123456789abcdef"[digit(device)];
		auto admin = pg::make_pool(admin_url_, { .capacity = 1 });
		pg::Session session(*admin);
		session.execute("CREATE EXTENSION IF NOT EXISTS vector SCHEMA public");
		session.execute("CREATE SCHEMA " + schema_);
		url_ = admin_url_ + (admin_url_.find('?') == std::string::npos ? "?" : "&") + "options=-csearch_path%3D" + schema_ + "%2Cpublic";
	}
	~TestSchema() {
		try {
			auto admin = pg::make_pool(admin_url_, { .capacity = 1 });
			pg::Session session(*admin);
			session.execute("DROP SCHEMA " + schema_ + " CASCADE");
		} catch (const std::exception& error) {
			std::cerr << "warning: could not drop test schema " << schema_ << ": " << error.what() << "\n";
		}
	}
	TestSchema(const TestSchema&) = delete;
	TestSchema& operator=(const TestSchema&) = delete;

	const std::string& url() const { return url_; }
	const std::string& name() const { return schema_; }
	std::unique_ptr<portus::DbPool> pool(pg::PoolPolicy policy = {}) const { return pg::make_pool(url_, policy); }

private:
	std::string admin_url_;
	std::string schema_;
	std::string url_;
};

}
