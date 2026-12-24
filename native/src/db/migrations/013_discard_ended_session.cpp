// Domain: persistence-schema
//migration 13: 終了したセッション由来で人間の答えが無い判断・質問の discard 状態 (src/db/migrations/013-discard-ended-session.ts、
//spec/feature/operations.md §14)。questions は status の CHECK を広げるため表を作り直す (全行をそのまま写す)。
//question_targets / question_answers が参照する親表なので rebuilds_referenced_table = true
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

#include <string>

#include "domain/discard.hpp"

namespace gn::db::migrations {

namespace {

void up(lapilli::sqlite::Database& database) {
	if (!has_column(database, "clone_cards", "discarded_at")) {
		database.exec(R"SQL(ALTER TABLE clone_cards ADD COLUMN discarded_at INTEGER NULL
           CHECK (discarded_at IS NULL OR discarded_at > 0))SQL");
	}
	if (!has_column(database, "clone_cards", "discard_reason")) {
		database.exec(std::string(R"SQL(ALTER TABLE clone_cards ADD COLUMN discard_reason TEXT NULL
           CHECK ((discard_reason IS NULL) = (discarded_at IS NULL)
             AND (discard_reason IS NULL OR discard_reason IN ()SQL") + sql_in_list(domain::DISCARD_REASONS) + R"SQL())))SQL");
	}
	//活性判定はほぼ全行に一致するので、discard 済みだけを覆う部分索引 (004 の retired_at と同じ)
	database.exec(R"SQL(
      CREATE INDEX IF NOT EXISTS idx_clone_cards_discarded_at
        ON clone_cards(discarded_at) WHERE discarded_at IS NOT NULL;
    )SQL");

	if (has_column(database, "questions", "discarded_at")) return;
	database.exec(std::string(R"SQL(
      CREATE TABLE questions_v13 (
        id TEXT PRIMARY KEY,
        question TEXT NOT NULL,
        context TEXT NOT NULL,
        category TEXT NOT NULL REFERENCES card_categories(name),
        domain TEXT NOT NULL CHECK (domain IN ('work', 'hobby')),
        visibility TEXT NOT NULL CHECK (visibility IN ('public', 'sensitive')),
        gap_kind TEXT NOT NULL CHECK (gap_kind IN (
          'low-confidence', 'contradiction', 'category-gap', 'retrieval-miss', 'curation'
        )),
        status TEXT NOT NULL DEFAULT 'open' CHECK (status IN (
          'open', 'answered', 'dismissed', 'discarded'
        )),
        asked_at INTEGER NULL,
        answered_at INTEGER NULL,
        discord_message_id TEXT NULL,
        created_at INTEGER NOT NULL,
        discarded_at INTEGER NULL CHECK (discarded_at IS NULL OR discarded_at > 0),
        discard_reason TEXT NULL CHECK (discard_reason IS NULL OR discard_reason IN ()SQL") + sql_in_list(domain::DISCARD_REASONS) + R"SQL()),
        CHECK ((status = 'discarded') = (discarded_at IS NOT NULL)),
        CHECK ((discard_reason IS NULL) = (discarded_at IS NULL))
      );

      INSERT INTO questions_v13(
        id, question, context, category, domain, visibility, gap_kind, status,
        asked_at, answered_at, discord_message_id, created_at
      )
      SELECT id, question, context, category, domain, visibility, gap_kind, status,
             asked_at, answered_at, discord_message_id, created_at
        FROM questions;
      DROP TABLE questions;
      ALTER TABLE questions_v13 RENAME TO questions;

      CREATE INDEX IF NOT EXISTS idx_questions_status ON questions(status);
    )SQL");
}

}

Migration discard_ended_session_migration() {
	return { 13, R"SQL(discarded state for judgments and questions from ended sessions)SQL", true, &up };
}

}
