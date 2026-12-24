// Domain: persistence-schema
//migration 7: 質問の根拠の意味を分ける (src/db/migrations/007-question-target-semantics.ts)。
//card-context (矛盾ペアの表示用、複数の質問に出てよい) と category を足し、重複排除は部分 UNIQUE 索引にする
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

namespace gn::db::migrations {

namespace {

void up(lapilli::sqlite::Database& database) {
	database.exec(R"SQL(
      ALTER TABLE question_targets RENAME TO question_targets_v6;

      CREATE TABLE question_targets (
        id TEXT PRIMARY KEY,
        question_id TEXT NOT NULL REFERENCES questions(id),
        target_kind TEXT NOT NULL CHECK (target_kind IN (
          'card', 'card-context', 'card-pair', 'query_log', 'category'
        )),
        target_id TEXT NOT NULL
      );

      INSERT INTO question_targets(id, question_id, target_kind, target_id)
      SELECT id, question_id, target_kind, target_id FROM question_targets_v6;
      DROP TABLE question_targets_v6;

      CREATE INDEX idx_question_targets_question_id
        ON question_targets(question_id);
      CREATE UNIQUE INDEX idx_question_targets_dedupe
        ON question_targets(target_kind, target_id)
        WHERE target_kind IN ('card', 'card-pair', 'query_log', 'category');
    )SQL");
}

}

Migration question_target_semantics_migration() {
	return { 7, R"SQL(question target semantics for contradiction context and category gaps)SQL", false, &up };
}

}
