// Domain: persistence-schema
//@spec questions / question_targets
//PostgreSQL 版の v16: 質問の根拠 (question_targets) を記録した順に読むための足し分。PostgreSQL 版だけの版
//  SQLite 版は question_id の索引から rowid 順に読むので、根拠は入れた順に並ぶ (矛盾の質問は card-pair → card-context の順)。
//  PostgreSQL には rowid が無いので、挿入順の連番の列を足す (v14 の改訂・v15 の評価の seq と同じ)
#include "pg/migrations/migrations.hpp"

#include <array>
#include <string_view>

namespace gn::pg {
namespace {

constexpr std::array<std::string_view, 3> STATEMENTS{
	"ALTER TABLE question_targets ADD COLUMN seq BIGINT GENERATED ALWAYS AS IDENTITY",
	"DROP INDEX idx_question_targets_question_id",
	"CREATE INDEX idx_question_targets_question_id ON question_targets(question_id, seq)",
};

}

const PgMigration& v16_question_target_order() {
	static const PgMigration migration{ 16, "question_targets_insert_order", STATEMENTS };
	return migration;
}

}
