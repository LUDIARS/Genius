// Domain: persistence-schema
//migration 4: 置き換え先の無い retire のための clone_cards.retired_at (src/db/migrations/004-card-retirement.ts、
//spec/feature/operations.md §5)。NULL = 活性 (既存行は backfill なしで活性のまま)。retire 済みだけを覆う部分索引
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

namespace gn::db::migrations {

namespace {

void up(lapilli::sqlite::Database& database) {
	//SQLite に ADD COLUMN IF NOT EXISTS は無いので手で冪等にする。DEFAULT を付けない (既存行は NULL = 活性)
	if (!has_column(database, "clone_cards", "retired_at")) {
		database.exec(R"SQL(ALTER TABLE clone_cards ADD COLUMN retired_at INTEGER NULL)SQL");
	}
	database.exec(R"SQL(
      CREATE INDEX IF NOT EXISTS idx_clone_cards_retired_at
        ON clone_cards(retired_at) WHERE retired_at IS NOT NULL;
    )SQL");
}

}

Migration card_retirement_migration() {
	return { 4, R"SQL(clone_cards.retired_at for replacement-less retirement)SQL", false, &up };
}

}
