// Domain: persistence-schema
//gn::pg のプールと接続を本物の PostgreSQL で確かめる (GN_TEST_DATABASE_URL。無ければ飛ばす)
#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>

#include "check.hpp"
#include "pg/errors.hpp"
#include "pg_test_database.hpp"

namespace {

using namespace std::chrono_literals;

const gn::test::TestSchema& schema() {
	static const gn::test::TestSchema instance;
	return instance;
}

portus::DbDeadline soon(std::chrono::milliseconds budget = 10s) { return std::chrono::steady_clock::now() + budget; }

template <class Body>
gn::pg::StatementRejected rejection_of(Body&& body) {
	try {
		body();
	} catch (const gn::pg::StatementRejected& error) {
		return error;
	}
	throw gn::test::Failure("expected StatementRejected");
}

}

GN_TEST("binds text parameters and NULL, and returns rows as text") {
	auto pool = schema().pool();
	gn::pg::Session session(*pool);
	const auto rows = session.query("SELECT $1::text, $2::text IS NULL, 1.5::double precision, 9007199254740993::bigint",
		{ std::string_view("日本語"), std::nullopt });
	GN_CHECK_EQ(rows.size(), std::size_t{ 1 });
	GN_CHECK_EQ(*rows[0][0], std::string("日本語"));
	GN_CHECK_EQ(*rows[0][1], std::string("t"));
	GN_CHECK_EQ(*rows[0][2], std::string("1.5"));
	GN_CHECK_EQ(*rows[0][3], std::string("9007199254740993"));
}

GN_TEST("a NULL column comes back as nullopt") {
	auto pool = schema().pool();
	gn::pg::Session session(*pool);
	const auto rows = session.query("SELECT NULL::text");
	GN_CHECK(!rows.at(0).at(0).has_value());
}

GN_TEST("a constraint violation reports SQLSTATE and constraint name without the value, and the connection stays usable") {
	auto pool = schema().pool({ .capacity = 1 });
	gn::pg::Session session(*pool);
	session.execute("CREATE TABLE pool_unique (id TEXT CONSTRAINT pool_unique_pkey PRIMARY KEY)");
	session.execute("INSERT INTO pool_unique VALUES ($1)", { std::string_view("secret-value") });
	const auto error = rejection_of([&] { session.execute("INSERT INTO pool_unique VALUES ($1)", { std::string_view("secret-value") }); });
	GN_CHECK_EQ(error.sqlstate(), std::string("23505"));
	GN_CHECK_EQ(error.constraint(), std::string("pool_unique_pkey"));
	GN_CHECK(std::string(error.what()).find("secret-value") == std::string::npos);
	GN_CHECK_EQ(session.query("SELECT count(*) FROM pool_unique").at(0).at(0).value(), std::string("1"));
}

GN_TEST("a syntax error is a rejection, not a disconnect") {
	auto pool = schema().pool();
	gn::pg::Session session(*pool);
	GN_CHECK_EQ(rejection_of([&] { session.execute("SELEC 1"); }).sqlstate(), std::string("42601"));
	GN_CHECK_EQ(session.query("SELECT 2").at(0).at(0).value(), std::string("2"));
}

GN_TEST("transaction rolls back when the body throws, and commits otherwise") {
	auto pool = schema().pool();
	gn::pg::Session session(*pool);
	session.execute("CREATE TABLE pool_tx (n INTEGER)");
	GN_CHECK_THROWS_WITH(session.transaction([&] {
		session.execute("INSERT INTO pool_tx VALUES (1)");
		throw std::runtime_error("abort on purpose");
	}), std::runtime_error, "abort on purpose");
	session.transaction([&] { session.execute("INSERT INTO pool_tx VALUES (2)"); });
	const auto rows = session.query("SELECT n FROM pool_tx");
	GN_CHECK_EQ(rows.size(), std::size_t{ 1 });
	GN_CHECK_EQ(*rows[0][0], std::string("2"));
}

GN_TEST("nested transactions roll back only the inner part, even after a failed statement") {
	auto pool = schema().pool();
	gn::pg::Session session(*pool);
	session.execute("CREATE TABLE pool_nested (n INTEGER PRIMARY KEY)");
	session.transaction([&] {
		session.execute("INSERT INTO pool_nested VALUES (1)");
		GN_CHECK_EQ(session.transaction_depth(), 1);
		//内側の失敗した文は外側のトランザクションを壊さない (ROLLBACK TO で戻る)
		GN_CHECK_EQ(rejection_of([&] {
			session.transaction([&] {
				session.execute("INSERT INTO pool_nested VALUES (2)");
				session.execute("INSERT INTO pool_nested VALUES (1)");
			});
		}).sqlstate(), std::string("23505"));
		GN_CHECK_EQ(session.transaction_depth(), 1);
		session.transaction([&] { session.execute("INSERT INTO pool_nested VALUES (3)"); });
	});
	GN_CHECK_EQ(session.transaction_depth(), 0);
	GN_CHECK_EQ(*session.query("SELECT string_agg(n::text, ',' ORDER BY n) FROM pool_nested").at(0).at(0), std::string("1,3"));
}

GN_TEST("a statement past its deadline throws DbTimeout and the pool still serves the next lease") {
	auto pool = schema().pool({ .capacity = 1 });
	{
		auto connection = pool->acquire(soon());
		GN_CHECK_THROWS(connection->query({ "SELECT pg_sleep(5)", {}, 1 }, soon(300ms)));
	}
	gn::pg::Session session(*pool);
	GN_CHECK_EQ(session.query("SELECT 3").at(0).at(0).value(), std::string("3"));
}

GN_TEST("the deadline error is DbTimeout") {
	auto pool = schema().pool({ .capacity = 1 });
	auto connection = pool->acquire(soon());
	bool timed_out = false;
	try {
		(void)connection->query({ "SELECT pg_sleep(5)", {}, 1 }, soon(300ms));
	} catch (const portus::DbTimeout&) {
		timed_out = true;
	}
	GN_CHECK(timed_out);
}

GN_TEST("acquire beyond capacity waits and then throws DbTimeout") {
	auto pool = schema().pool({ .capacity = 1 });
	auto held = pool->acquire(soon());
	bool timed_out = false;
	try {
		(void)pool->acquire(soon(300ms));
	} catch (const portus::DbTimeout&) {
		timed_out = true;
	}
	GN_CHECK(timed_out);
}

GN_TEST("a released lease is reused") {
	auto pool = schema().pool({ .capacity = 1 });
	std::string first;
	{
		gn::pg::Session session(*pool);
		first = session.query("SELECT pg_backend_pid()").at(0).at(0).value();
	}
	gn::pg::Session session(*pool);
	GN_CHECK_EQ(session.query("SELECT pg_backend_pid()").at(0).at(0).value(), first);
}

GN_TEST("more rows than max_rows is a length_error, and the pool replaces the abandoned connection") {
	//途中で読むのをやめた接続は状態が読めないので捨てる (Actio と同じ)。同じ Session は使えず、次の Lease は新しい接続
	auto pool = schema().pool({ .capacity = 1 });
	{
		gn::pg::Session session(*pool);
		GN_CHECK_THROWS_WITH(session.query("SELECT generate_series(1, 3)", {}, 2), std::length_error, "exceeded");
		GN_CHECK_THROWS(session.query("SELECT 4"));
	}
	gn::pg::Session session(*pool);
	GN_CHECK_EQ(session.query("SELECT 4").at(0).at(0).value(), std::string("4"));
}

GN_TEST("options in the URL (search_path) survive alongside the pool's statement_timeout") {
	auto pool = schema().pool({ .statement_timeout = std::chrono::milliseconds{ 4321 } });
	gn::pg::Session session(*pool);
	GN_CHECK_EQ(session.query("SELECT current_schema()").at(0).at(0).value(), schema().name());
	GN_CHECK_EQ(session.query("SHOW statement_timeout").at(0).at(0).value(), std::string("4321ms"));
}

GN_TEST_MAIN()
