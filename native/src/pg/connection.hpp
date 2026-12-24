// Domain: persistence-schema
#pragma once
//プールから借りた 1 本の接続 (Actio の PostgresConnection と同じ方式)。持っているワーカーだけが触る
#include <chrono>
#include <string>
#include <string_view>

#include "pg/wire.hpp"

namespace gn::pg {

class PgConnection : public portus::DbConnection {
public:
	explicit PgConnection(const PoolPolicy& policy);
	void begin(portus::DbDeadline deadline) override;
	//PostgreSQL が commit を確かに返したときだけ戻る
	void commit(portus::DbDeadline deadline) override;
	//SQL のエラーや明示の中止の後、接続を待機の状態に戻す
	void rollback(portus::DbDeadline deadline) override;

protected:
	PgHandle connection_;

private:
	void execute(const portus::DbQuery& request, portus::DbDeadline deadline, portus::DbResult& result) override;
	void run(const portus::DbQuery& query, portus::DbDeadline deadline, portus::DbResult* rows, std::string_view command_tag = {});
	const std::chrono::milliseconds statement_timeout_;
};

}
