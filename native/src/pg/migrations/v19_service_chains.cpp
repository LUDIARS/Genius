// Domain: persistence-schema
//@spec サービス間のチェーンの記録
#include "pg/migrations/migrations.hpp"

namespace gn::pg {
namespace {

//ほかのサービスが始めたチェーンの記録 (portus::ChainRecord の JSON)。再起動の後も、同じ要求に同じ答えを返すために残す。
//期限の過ぎた行は、サービス間の接続が消す
constexpr std::string_view STATEMENTS[] = {
	R"(CREATE TABLE service_chains (
		service TEXT NOT NULL,
		chain TEXT NOT NULL,
		call TEXT NOT NULL,
		record TEXT NOT NULL,
		updated_at BIGINT NOT NULL,
		PRIMARY KEY (service, chain, call)
	))",
};

}

const PgMigration& v19_service_chains() {
	static const PgMigration migration{ 19, "service_chains", STATEMENTS };
	return migration;
}

}
