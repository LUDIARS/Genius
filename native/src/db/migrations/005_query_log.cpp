// Domain: persistence-schema
//migration 5: 検索ミス計測の query_log (src/db/migrations/005-query-log.ts、spec/feature/active-questioning.md §1.2)。
//生のクエリ文なのでカードとは分ける: 公開 export に含めない・カード DTO に出さない・保持期間付き
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

namespace gn::db::migrations {

namespace {

void up(lapilli::sqlite::Database& database) {
	database.exec(R"SQL(
      CREATE TABLE IF NOT EXISTS query_log (
        id TEXT PRIMARY KEY,
        text TEXT NOT NULL,
        domain TEXT NULL CHECK (domain IN ('work', 'hobby')),
        visibility TEXT NULL CHECK (visibility IN ('public', 'sensitive')),
        categories TEXT NULL,
        top_similarity REAL NULL,
        result_count INTEGER NOT NULL,
        created_at INTEGER NOT NULL
      );
      -- 保持期間削除と retrieval-miss 検出 (top_similarity の低い順) の両方が
      -- created_at 範囲で絞るので、時系列の索引だけ張る。
      CREATE INDEX IF NOT EXISTS idx_query_log_created_at ON query_log(created_at);
    )SQL");
}

}

Migration query_log_migration() {
	return { 5, R"SQL(query_log for retrieval-miss measurement)SQL", false, &up };
}

}
