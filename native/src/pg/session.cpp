// Domain: persistence-schema
#include "pg/session.hpp"

#include <string>

namespace gn::pg {

Session::Session(portus::DbPool& pool, std::chrono::milliseconds budget)
	: connection_(pool.acquire(std::chrono::steady_clock::now() + budget)), budget_(budget) {}

std::vector<portus::DbRow> Session::query(std::string_view sql, std::vector<portus::DbText> params, std::size_t max_rows) {
	return connection_->query({ sql, std::move(params), max_rows }, deadline());
}

Session::Scope Session::open_scope() {
	const int depth = depth_ + 1;
	if (depth == 1) connection_->begin(deadline());
	else execute("SAVEPOINT gn_sp_" + std::to_string(depth));
	depth_ = depth;
	return { depth };
}

void Session::close_scope(const Scope& scope) {
	depth_ = scope.depth - 1;
	if (scope.depth == 1) connection_->commit(deadline());
	else execute("RELEASE SAVEPOINT gn_sp_" + std::to_string(scope.depth));
}

void Session::abandon_scope(const Scope& scope) noexcept {
	depth_ = scope.depth - 1;
	try {
		if (scope.depth == 1) {
			connection_->rollback(deadline());
		} else {
			const std::string name = "gn_sp_" + std::to_string(scope.depth);
			execute("ROLLBACK TO SAVEPOINT " + name);
			execute("RELEASE SAVEPOINT " + name);
		}
	} catch (...) {
		//接続が壊れていれば Lease が捨てる。元の例外を投げ直すのは呼び出し側
	}
}

void Session::execute(std::string_view sql, std::vector<portus::DbText> params) {
	(void)connection_->query({ sql, std::move(params), 0 }, deadline());
}

}
