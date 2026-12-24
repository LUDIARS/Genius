// Domain: persistence-schema
//PostgreSQL 版の v15: 評価の新しい順 (recent) を SQLite 版と同じに並べるための足し分。PostgreSQL 版だけの版
//  SQLite 版は同じ created_at の中を rowid の逆順で並べる。PostgreSQL には無いので、挿入順の連番の列を足す (v14 の改訂の seq と同じ)
#include "pg/migrations/migrations.hpp"

#include <array>
#include <string_view>

namespace gn::pg {
namespace {

constexpr std::array<std::string_view, 3> STATEMENTS{
	//既にある行には今の物理的な順で番号が振られる (v14 までの PostgreSQL の DB は W6 の移行の前には使っていない)
	"ALTER TABLE card_feedback ADD COLUMN seq BIGINT GENERATED ALWAYS AS IDENTITY",
	"DROP INDEX idx_card_feedback_card",
	"CREATE INDEX idx_card_feedback_card ON card_feedback(card_id, created_at, seq)",
};

}

const PgMigration& v15_feedback_order() {
	static const PgMigration migration{ 15, "card_feedback_insert_order", STATEMENTS };
	return migration;
}

}
