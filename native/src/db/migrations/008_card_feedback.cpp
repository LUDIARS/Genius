// Domain: persistence-schema
//migration 8: 利用側サービスからのカード評価と、評価による自動 retire (src/db/migrations/008-card-feedback.ts、
//spec/feature/card-feedback.md §3)。評価の語彙と上限は domain/feedback.hpp が正本 (CHECK に二重に書かない)
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

#include <string>

#include "domain/feedback.hpp"

namespace gn::db::migrations {

namespace {

void up(lapilli::sqlite::Database& database) {
	database.exec(std::string(R"SQL(
      CREATE TABLE IF NOT EXISTS card_feedback (
        id         TEXT PRIMARY KEY,
        card_id    TEXT NOT NULL REFERENCES clone_cards(id) ON DELETE CASCADE,
        rating     TEXT NOT NULL CHECK (rating IN ()SQL") + sql_in_list(domain::CARD_FEEDBACK_RATINGS) + R"SQL()),
        -- 由来クエリ。query_log は保持期間で消えるので FK は張らない
        -- (消えた過去クエリのために評価まで消さない)。
        query_id   TEXT NULL CHECK (query_id IS NULL OR length(query_id) BETWEEN 1 AND 64),
        source     TEXT NULL CHECK (
          source IS NULL OR length(source) BETWEEN 1 AND )SQL" + std::to_string(domain::MAX_FEEDBACK_SOURCE_LENGTH) + R"SQL(
        ),
        note       TEXT NULL CHECK (
          note IS NULL OR length(note) BETWEEN 1 AND )SQL" + std::to_string(domain::MAX_FEEDBACK_NOTE_LENGTH) + R"SQL(
        ),
        created_at INTEGER NOT NULL
      );
      -- 集計は常に card_id で絞り、再アーカイブ抑止で created_at を比較する。
      CREATE INDEX IF NOT EXISTS idx_card_feedback_card
        ON card_feedback(card_id, created_at);
    )SQL");

	//SQLite に ADD COLUMN IF NOT EXISTS は無いので手で冪等にする (004 と同じ)
	if (!has_column(database, "clone_cards", "retired_reason")) {
		//NULL = 由来不明 / 人が落とした (既存行はすべてこれ)。'feedback' = 評価によって自動で落ちた
		database.exec(R"SQL(ALTER TABLE clone_cards ADD COLUMN retired_reason TEXT NULL )SQL" R"SQL(CHECK (retired_reason IS NULL OR retired_reason = 'feedback'))SQL");
	}
	if (!has_column(database, "clone_cards", "feedback_reset_at")) {
		//再アーカイブ抑止。人が un-retire した時刻を入れ、以後はそれより新しい評価だけを数える
		database.exec(R"SQL(ALTER TABLE clone_cards ADD COLUMN feedback_reset_at INTEGER NULL)SQL");
	}
}

}

Migration card_feedback_migration() {
	return { 8, R"SQL(card_feedback and feedback-driven archival)SQL", false, &up };
}

}
