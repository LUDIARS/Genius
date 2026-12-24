// Domain: persistence-schema
//PostgreSQL 版の v17: ingest_failures.mtime_ms を小数の ms で持つ。PostgreSQL 版だけの版
//  リーダの mtimeMs は fs.Stats.mtimeMs と同じ小数の ms (C++ 版も ns の精度から作る)。SQLite 版は INTEGER の列に REAL の値を
//  そのまま入れられるが、PostgreSQL の BIGINT は小数の綴りを断る。--retry-failed は残した mtimeMs で文書を組み直すので、
//  丸めずに DOUBLE PRECISION で持つ
#include "pg/migrations/migrations.hpp"

#include <array>
#include <string_view>

namespace gn::pg {
namespace {

constexpr std::array<std::string_view, 1> STATEMENTS{
	"ALTER TABLE ingest_failures ALTER COLUMN mtime_ms TYPE DOUBLE PRECISION",
};

}

const PgMigration& v17_ingest_failure_mtime() {
	static const PgMigration migration{ 17, "ingest_failures_fractional_mtime", STATEMENTS };
	return migration;
}

}
