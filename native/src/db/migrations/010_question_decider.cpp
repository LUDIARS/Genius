// Domain: persistence-schema
//migration 10: 判断者をカードと回答に記録する (src/db/migrations/010-question-decider.ts、spec/feature/active-questioning.md §4)。
//どちらも NULL 可で足し、backfill しない (判断者を偽って埋めるより、不明のまま残す)。空文字は CHECK で弾く
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

namespace gn::db::migrations {

namespace {

void up(lapilli::sqlite::Database& database) {
	//SQLite に ADD COLUMN IF NOT EXISTS は無いので手で冪等にする
	if (!has_column(database, "clone_cards", "decided_by")) {
		database.exec(R"SQL(ALTER TABLE clone_cards ADD COLUMN decided_by TEXT NULL
           CHECK (decided_by IS NULL OR length(decided_by) BETWEEN 1 AND 64))SQL");
	}
	if (!has_column(database, "question_answers", "answered_by")) {
		database.exec(R"SQL(ALTER TABLE question_answers ADD COLUMN answered_by TEXT NULL
           CHECK (answered_by IS NULL OR length(answered_by) BETWEEN 1 AND 64))SQL");
	}
	//判断者不明の行が大多数なので、非 NULL だけを覆う部分索引
	database.exec(R"SQL(
      CREATE INDEX IF NOT EXISTS idx_clone_cards_decided_by
        ON clone_cards(decided_by) WHERE decided_by IS NOT NULL;
    )SQL");
}

}

Migration question_decider_migration() {
	return { 10, R"SQL(decided_by / answered_by for per-user judgment scoping)SQL", false, &up };
}

}
