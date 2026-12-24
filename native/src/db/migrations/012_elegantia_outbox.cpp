// Domain: persistence-schema
//migration 12: Elegantia 登録の outbox (src/db/migrations/012-elegantia-outbox.ts、spec/feature/elegantia-route.md §4)。
//カード本文は持たない (送信時に clone_cards から読み直す)。未処理行だけを部分索引で引く
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

#include <string>

#include "elegantia/elegantia_outbox_states.hpp"

namespace gn::db::migrations {

namespace {

void up(lapilli::sqlite::Database& database) {
	database.exec(std::string(R"SQL(
      CREATE TABLE IF NOT EXISTS elegantia_outbox (
        card_id      TEXT PRIMARY KEY REFERENCES clone_cards(id) ON DELETE CASCADE,
        state        TEXT NOT NULL CHECK (state IN ()SQL") + sql_in_list(elegantia::ELEGANTIA_OUTBOX_STATES) + R"SQL()),
        probability  REAL NULL CHECK (probability IS NULL OR (probability >= 0 AND probability <= 1)),
        elegantia_id TEXT NULL CHECK (elegantia_id IS NULL OR length(elegantia_id) BETWEEN 1 AND 128),
        attempts     INTEGER NOT NULL DEFAULT 0 CHECK (attempts >= 0),
        last_error   TEXT NULL,
        created_at   INTEGER NOT NULL,
        updated_at   INTEGER NOT NULL,
        sent_at      INTEGER NULL,
        CHECK ((state = 'sent') = (elegantia_id IS NOT NULL))
      );
      CREATE INDEX IF NOT EXISTS idx_elegantia_outbox_pending
        ON elegantia_outbox(created_at, card_id)
        WHERE state IN ('pending-classify', 'pending-send');
    )SQL");
}

}

Migration elegantia_outbox_migration() {
	return { 12, R"SQL(elegantia antipattern outbox)SQL", false, &up };
}

}
