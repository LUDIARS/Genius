// Domain: persistence-schema
#pragma once
//マイグレーションの一覧 (src/db/migrations/index.ts の移植)。1 本 = 1 ファイル (NNN_<名前>.cpp)
#include <span>

#include "db/migrations/migration.hpp"

namespace gn::db::migrations {

Migration initial_migration();
Migration ingest_failures_migration();
Migration category_cards_migration();
Migration card_retirement_migration();
Migration query_log_migration();
Migration questions_migration();
Migration question_target_semantics_migration();
Migration card_feedback_migration();
Migration issue_discovery_category_migration();
Migration question_decider_migration();
Migration card_outcomes_and_seats_migration();
Migration elegantia_outbox_migration();
Migration discard_ended_session_migration();

//版の昇順の全マイグレーション (Node 版の MIGRATIONS と同じ並び)
std::span<const Migration> all();

}
