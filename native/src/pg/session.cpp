#include "pg/session.hpp"

namespace gn::pg {

Session::Session(portus::DbPool& pool, std::chrono::milliseconds budget)
	: connection_(pool.acquire(std::chrono::steady_clock::now() + budget)), budget_(budget) {}

std::vector<portus::DbRow> Session::query(std::string_view sql, std::vector<portus::DbText> params, std::size_t max_rows) {
	return connection_->query({ sql, std::move(params), max_rows }, deadline());
}

void Session::execute(std::string_view sql, std::vector<portus::DbText> params) {
	(void)connection_->query({ sql, std::move(params), 0 }, deadline());
}

}
