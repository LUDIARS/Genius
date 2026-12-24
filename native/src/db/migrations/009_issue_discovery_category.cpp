// Domain: persistence-schema
//migration 9: 課題発見判断のカテゴリーを統制語彙に足す (src/db/migrations/009-issue-discovery-category.ts)
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

#include <string_view>

namespace gn::db::migrations {

namespace {

void up(lapilli::sqlite::Database& database) {
	database.prepare(R"SQL(INSERT OR IGNORE INTO card_categories(name, description, created_at) VALUES (?, ?, ?))SQL")
		.bind_all(std::string_view(R"SQL(issue-discovery)SQL"), std::string_view(R"SQL(課題発見判断 — 問題の上流原因の指摘・将来リスクの提起・課題の起案)SQL"), now_ms())
		.run();
}

}

Migration issue_discovery_category_migration() {
	return { 9, R"SQL(issue-discovery card category)SQL", false, &up };
}

}
