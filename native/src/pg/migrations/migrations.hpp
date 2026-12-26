// Domain: persistence-schema
#pragma once
//PostgreSQL 版の全マイグレーション (版の昇順)
//  PostgreSQL 版は SQLite 版 (src/db/migrations/) の v13 までを 1 本の基準 (v13) にまとめて始める。
//  SQLite 版は v13 で止める (Node 版は機能を足さず W7 で消す、2026-12-15)。v14 以降は PostgreSQL 版だけに足す
#include <span>

#include "pg/migrations/migration.hpp"

namespace gn::pg {

std::span<const PgMigration> all_pg_migrations();

//v13 の基準 (baseline_v13.cpp)
const PgMigration& baseline_v13();
//v14 カードの repository の書き込み版・改訂の記録順・カテゴリの初期の語彙 (v14_card_store.cpp)
const PgMigration& v14_card_store();
//v15 評価の記録順 (v15_feedback_order.cpp)
const PgMigration& v15_feedback_order();
//v16 質問の根拠の記録順 (v16_question_target_order.cpp)
const PgMigration& v16_question_target_order();
//v17 失敗した文書の mtime を小数の ms で (v17_ingest_failure_mtime.cpp)
const PgMigration& v17_ingest_failure_mtime();
//v18 行動ログからの outcome の案 (v18_outcome_proposals.cpp)
const PgMigration& v18_outcome_proposals();
//v19 ほかのサービスが始めたチェーンの記録 (v19_service_chains.cpp)
const PgMigration& v19_service_chains();

}
