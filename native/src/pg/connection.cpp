// Domain: persistence-schema
//@spec 8. 人間の判断が要ること
#include "pg/connection.hpp"

#include <algorithm>
#include <stdexcept>

#include "pg/errors.hpp"

namespace gn::pg {
namespace {

enum class Outcome { pending, success, rejected, timed_out };

struct Observed {
	Outcome outcome = Outcome::pending;
	std::string sqlstate;
	std::string constraint;
};

Observed observe(PGresult& response, portus::DbResult* rows, std::string_view command_tag) {
	switch (PQresultStatus(&response)) {
	case PGRES_SINGLE_TUPLE:
		if (rows == nullptr) throw portus::DbDisconnected("Unexpected PostgreSQL transaction response");
		append_row(response, *rows);
		return {};
	case PGRES_COMMAND_OK:
	case PGRES_TUPLES_OK:
		if (command_tag.empty() || command_tag == PQcmdStatus(&response)) return { Outcome::success, {}, {} };
		return { Outcome::rejected, "unexpected command status", {} };
	case PGRES_FATAL_ERROR: {
		const char* state = PQresultErrorField(&response, PG_DIAG_SQLSTATE);
		if (state == nullptr) throw portus::DbDisconnected("PostgreSQL command response lost");
		if (std::string_view(state) == "57014") return { Outcome::timed_out, state, {} };
		const char* constraint = PQresultErrorField(&response, PG_DIAG_CONSTRAINT_NAME);
		return { Outcome::rejected, state, constraint == nullptr ? std::string() : std::string(constraint) };
	}
	default:
		//COPY と protocol のエラーは普通の結果の行として読み切れない
		throw portus::DbDisconnected("Unsupported PostgreSQL command response");
	}
}

}

PgConnection::PgConnection(const PoolPolicy& policy) : connection_(nullptr, PQfinish), statement_timeout_(policy.statement_timeout) {}

void PgConnection::begin(portus::DbDeadline deadline) {
	if (connection_ && PQtransactionStatus(connection_.get()) != PQTRANS_IDLE) throw std::logic_error("PostgreSQL transaction already active");
	run({ "BEGIN", {}, 0 }, deadline, nullptr, "BEGIN");
}

void PgConnection::commit(portus::DbDeadline deadline) {
	if (connection_ && PQtransactionStatus(connection_.get()) != PQTRANS_INTRANS) throw std::logic_error("PostgreSQL transaction cannot commit");
	run({ "COMMIT", {}, 0 }, deadline, nullptr, "COMMIT");
}

void PgConnection::rollback(portus::DbDeadline deadline) {
	if (connection_ && PQtransactionStatus(connection_.get()) == PQTRANS_IDLE) return;
	run({ "ROLLBACK", {}, 0 }, deadline, nullptr, "ROLLBACK");
}

void PgConnection::execute(const portus::DbQuery& request, portus::DbDeadline deadline, portus::DbResult& result) {
	run(request, deadline, &result);
}

void PgConnection::run(const portus::DbQuery& query, portus::DbDeadline deadline, portus::DbResult* rows, std::string_view command_tag) {
	deadline = std::min(deadline, std::chrono::steady_clock::now() + statement_timeout_);
	require_time(deadline);
	if (!connection_) throw portus::DbDisconnected("PostgreSQL lease invalidated");
	Observed final_state;
	try {
		send_query(*connection_, query, deadline);
		while (const PgResult response = read_result(*connection_, deadline)) {
			Observed seen = observe(*response, rows, command_tag);
			if (seen.outcome != Outcome::pending) final_state = std::move(seen);
		}
		if (PQstatus(connection_.get()) != CONNECTION_OK || final_state.outcome == Outcome::pending) {
			throw portus::DbDisconnected("PostgreSQL response incomplete");
		}
	} catch (...) {
		//読み残しのある応答や、結果の分からない書き込みの接続は待機のプールへ戻さない
		connection_.reset();
		throw;
	}
	if (final_state.outcome == Outcome::timed_out) throw portus::DbTimeout("PostgreSQL statement canceled");
	if (final_state.outcome == Outcome::rejected) throw StatementRejected(final_state.sqlstate, final_state.constraint);
}

}
