// Domain: persistence-schema
#include "db/migrations/migrations.hpp"

#include <vector>

namespace gn::db::migrations {

std::span<const Migration> all() {
	//最初の呼び出しで 1 回だけ作る (C++11 以降の関数内 static の初期化はスレッド安全)
	static const std::vector<Migration> migrations = {
		initial_migration(),
		ingest_failures_migration(),
		category_cards_migration(),
		card_retirement_migration(),
		query_log_migration(),
		questions_migration(),
		question_target_semantics_migration(),
		card_feedback_migration(),
		issue_discovery_category_migration(),
		question_decider_migration(),
		card_outcomes_and_seats_migration(),
		elegantia_outbox_migration(),
		discard_ended_session_migration(),
	};
	return migrations;
}

}
