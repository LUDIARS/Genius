// Domain: persistence-schema
//@spec 8. 人間の判断が要ること
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#else
#include <cerrno>
#include <poll.h>
#endif

#include "pg/wire.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

#include <lorica/byte_view.hpp>
#include <lorica/input_budget.hpp>

namespace gn::pg {

using Clock = std::chrono::steady_clock;

void require_time(portus::DbDeadline deadline) {
	if (Clock::now() >= deadline) throw portus::DbTimeout("PostgreSQL deadline expired");
}

namespace {

//シグナルや poll の切り上げで期限を延ばさない
void wait_socket(PGconn& connection, bool writing, portus::DbDeadline deadline) {
	const auto events = static_cast<short>(writing ? POLLIN | POLLOUT : POLLIN);
	const int socket = PQsocket(&connection);
	if (socket < 0) throw portus::DbDisconnected("PostgreSQL socket unavailable");
	for (;;) {
		require_time(deadline);
		const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
		const auto timeout = std::clamp(remaining, std::chrono::milliseconds{ 1 }, std::chrono::milliseconds{ std::numeric_limits<int>::max() });
#ifdef _WIN32
		WSAPOLLFD descriptor{ static_cast<SOCKET>(socket), events, 0 };
		const int ready = WSAPoll(&descriptor, 1, static_cast<int>(timeout.count()));
		if (ready < 0 && WSAGetLastError() == WSAEINTR) continue;
#else
		pollfd descriptor{ socket, events, 0 };
		const int ready = ::poll(&descriptor, 1, static_cast<int>(timeout.count()));
		if (ready < 0 && errno == EINTR) continue;
#endif
		if (ready < 0 || (descriptor.revents & POLLNVAL) != 0) throw portus::DbDisconnected("PostgreSQL socket poll failed");
		if (ready == 0) continue;
		require_time(deadline);
		return;
	}
}

//サーバの NOTICE (CREATE EXTENSION IF NOT EXISTS の「既にある」など) は stderr へ出さない
void discard_notice(void*, const PGresult*) {}

void flush_query(PGconn& connection, portus::DbDeadline deadline) {
	for (int pending = PQflush(&connection); pending != 0; pending = PQflush(&connection)) {
		if (pending < 0) throw portus::DbDisconnected("PostgreSQL command flush failed");
		wait_socket(connection, true, deadline);
		if (PQconsumeInput(&connection) != 1) throw portus::DbDisconnected("PostgreSQL connection lost during send");
	}
}

}

std::optional<std::string> url_options(const std::string& url) {
	char* error = nullptr;
	std::unique_ptr<PQconninfoOption, decltype(&PQconninfoFree)> parsed(PQconninfoParse(url.c_str(), &error), PQconninfoFree);
	//エラー文は URL (パスワードを含み得る) の断片を含むので使わない
	if (error != nullptr) PQfreemem(error);
	if (!parsed) return std::nullopt;
	for (const PQconninfoOption* option = parsed.get(); option->keyword != nullptr; ++option) {
		if (std::string_view(option->keyword) == "options" && option->val != nullptr) return std::string(option->val);
	}
	return std::string();
}

PgHandle connect(const std::string& url, const PoolPolicy& policy, portus::DbDeadline deadline) {
	const std::string keepalive = std::to_string(policy.keepalive_idle.count());
	//URL の options (search_path など) は残し、statement_timeout を後ろに足す (同じ設定は後ろが勝つ)
	const auto url_given = url_options(url);
	if (!url_given) throw portus::DbDisconnected("PostgreSQL connection URL could not be parsed");
	const std::string options = *url_given + " -c statement_timeout=" + std::to_string(policy.statement_timeout.count());
	//dbname に URI を渡すと libpq は接続文字列として展開する。後ろの key は URI の同名の値より優先される
	const std::array<const char*, 6> keys{ "dbname", "options", "keepalives", "keepalives_idle", "client_encoding", nullptr };
	const std::array<const char*, 6> values{ url.c_str(), options.c_str(), "1", keepalive.c_str(), "UTF8", nullptr };
	require_time(deadline);
	PgHandle connection(PQconnectStartParams(keys.data(), values.data(), 1), PQfinish);
	require_time(deadline);
	if (!connection || PQstatus(connection.get()) == CONNECTION_BAD) throw portus::DbDisconnected("PostgreSQL connection failed");
	PQsetNoticeReceiver(connection.get(), discard_notice, nullptr);
	PostgresPollingStatusType status = PGRES_POLLING_WRITING;
	while (status == PGRES_POLLING_READING || status == PGRES_POLLING_WRITING || status == PGRES_POLLING_ACTIVE) {
		require_time(deadline);
		if (status != PGRES_POLLING_ACTIVE) wait_socket(*connection, status == PGRES_POLLING_WRITING, deadline);
		status = PQconnectPoll(connection.get());
	}
	require_time(deadline);
	if (status != PGRES_POLLING_OK || PQsetnonblocking(connection.get(), 1) != 0) throw portus::DbDisconnected("PostgreSQL connection failed");
	return connection;
}

void send_query(PGconn& connection, const portus::DbQuery& query, portus::DbDeadline deadline) {
	//libpq は終端のある文字列と、SQL の NULL には nullptr を要る。値を NUL 区切りで 1 本の buffer に詰め、
	//詰め終えてからポインタを取る (途中で buffer が伸びてもずれない)。std::vector<std::optional<std::string>> は
	//GCC 15 の -O2 + ASan で -Wmaybe-uninitialized の誤検知が出るので使わない
	const std::string sql(query.sql);
	constexpr std::size_t null_offset = std::numeric_limits<std::size_t>::max();
	std::string buffer;
	std::vector<std::size_t> offsets;
	offsets.reserve(query.params.size());
	lorica::input_budget budget({ portus::db_max_result_bytes, portus::db_max_params, portus::db_max_params, 1 });
	for (const auto& parameter : query.params) {
		if (!budget.consume(parameter ? parameter->size() : 0, 1, parameter ? 1 : 0)) throw std::length_error("PostgreSQL parameter budget exceeded");
		if (!parameter) {
			offsets.push_back(null_offset);
			continue;
		}
		offsets.push_back(buffer.size());
		buffer.append(*parameter);
		buffer.push_back('\0');
	}
	std::vector<const char*> values;
	values.reserve(offsets.size());
	for (const std::size_t offset : offsets) values.push_back(offset == null_offset ? nullptr : buffer.data() + offset);
	require_time(deadline);
	if (PQsendQueryParams(&connection, sql.c_str(), static_cast<int>(values.size()), nullptr, values.data(), nullptr, nullptr, 0) != 1
		|| PQsetSingleRowMode(&connection) != 1) {
		throw portus::DbDisconnected("PostgreSQL command could not be sent");
	}
	flush_query(connection, deadline);
}

PgResult read_result(PGconn& connection, portus::DbDeadline deadline) {
	require_time(deadline);
	while (PQisBusy(&connection) != 0) {
		wait_socket(connection, false, deadline);
		if (PQconsumeInput(&connection) != 1) throw portus::DbDisconnected("PostgreSQL response read failed");
	}
	return PgResult(PQgetResult(&connection), PQclear);
}

void append_row(const PGresult& row, portus::DbResult& result) {
	const int count = PQnfields(&row);
	if (count < 0 || static_cast<std::size_t>(count) > portus::db_max_columns) throw std::length_error("PostgreSQL column limit exceeded");
	std::vector<portus::DbText> fields;
	fields.reserve(static_cast<std::size_t>(count));
	for (int column = 0; column < count; ++column) {
		if (PQgetisnull(&row, 0, column) != 0) {
			fields.emplace_back();
			continue;
		}
		const char* value = PQgetvalue(&row, 0, column);
		const int length = PQgetlength(&row, 0, column);
		if (value == nullptr || length < 0 || static_cast<std::size_t>(length) > portus::db_max_value_bytes) throw std::length_error("PostgreSQL field limit exceeded");
		const auto bytes = std::as_bytes(std::span(value, static_cast<std::size_t>(length)));
		const auto field = lorica::byte_view::make(bytes.data(), bytes.size(), portus::db_max_value_bytes);
		if (!field) throw std::length_error("PostgreSQL field buffer unavailable");
		fields.emplace_back(std::string_view(value, field->size()));
	}
	result.append(fields);
}

}
