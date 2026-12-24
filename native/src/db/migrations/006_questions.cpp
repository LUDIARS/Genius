// Domain: persistence-schema
//migration 6: 補完質問 (能動学習) の 3 表 (src/db/migrations/006-questions.ts、spec/feature/active-questioning.md §2.1)。
//統制語彙 (gap_kind / status / target_kind / answered_via) は CHECK で止める
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

namespace gn::db::migrations {

namespace {

void up(lapilli::sqlite::Database& database) {
	database.exec(R"SQL(
      CREATE TABLE IF NOT EXISTS questions (
        id TEXT PRIMARY KEY,
        question TEXT NOT NULL,
        context TEXT NOT NULL,
        category TEXT NOT NULL REFERENCES card_categories(name),
        domain TEXT NOT NULL CHECK (domain IN ('work', 'hobby')),
        visibility TEXT NOT NULL CHECK (visibility IN ('public', 'sensitive')),
        gap_kind TEXT NOT NULL CHECK (gap_kind IN (
          'low-confidence', 'contradiction', 'category-gap', 'retrieval-miss', 'curation'
        )),
        status TEXT NOT NULL DEFAULT 'open' CHECK (status IN ('open', 'answered', 'dismissed')),
        asked_at INTEGER NULL,
        answered_at INTEGER NULL,
        discord_message_id TEXT NULL,
        created_at INTEGER NOT NULL
      );
      CREATE INDEX IF NOT EXISTS idx_questions_status ON questions(status);

      CREATE TABLE IF NOT EXISTS question_targets (
        id TEXT PRIMARY KEY,
        question_id TEXT NOT NULL REFERENCES questions(id),
        target_kind TEXT NOT NULL CHECK (target_kind IN ('card', 'card-pair', 'query_log')),
        target_id TEXT NOT NULL,
        UNIQUE (target_kind, target_id)
      );
      CREATE INDEX IF NOT EXISTS idx_question_targets_question_id
        ON question_targets(question_id);

      CREATE TABLE IF NOT EXISTS question_answers (
        id TEXT PRIMARY KEY,
        question_id TEXT NOT NULL REFERENCES questions(id),
        text TEXT NOT NULL,
        answered_via TEXT NOT NULL CHECK (answered_via IN ('ui', 'discord')),
        card_id TEXT NULL REFERENCES clone_cards(id),
        created_at INTEGER NOT NULL
      );
      CREATE INDEX IF NOT EXISTS idx_question_answers_question_id
        ON question_answers(question_id);
    )SQL");
}

}

Migration questions_migration() {
	return { 6, R"SQL(questions / question_targets / question_answers for active questioning)SQL", false, &up };
}

}
