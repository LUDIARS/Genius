// Domain: persistence-schema
//migration 3: カテゴリーの統制語彙・clone_cards.category・カードの改訂履歴 (src/db/migrations/003-category-cards.ts、
//spec/feature/operations.md §1.1)。語彙の外の category は DB のトリガで止める (黙って受けない・書き換えない)
#include "db/migrations/migrations.hpp"

#include "db/migrations/migration_support.hpp"

#include <array>
#include <string_view>
#include <utility>

namespace gn::db::migrations {

namespace {

//初期の統制語彙。入れた後は card_categories が実行時の正本で、この表は最初の投入にだけ使う
constexpr std::array<std::pair<std::string_view, std::string_view>, 8> SEED_CATEGORIES = { {
	{ R"SQL(impl-design)SQL", R"SQL(実装・設計判断)SQL" },
	{ R"SQL(review)SQL", R"SQL(レビュー観点・指摘基準)SQL" },
	{ R"SQL(ops-lifecycle)SQL", R"SQL(サービス起動・再起動・デプロイ判断)SQL" },
	{ R"SQL(delegation)SQL", R"SQL(Codex/Claude 委託の切り方・検証)SQL" },
	{ R"SQL(writing)SQL", R"SQL(記事・文体・対外表現)SQL" },
	{ R"SQL(data-privacy)SQL", R"SQL(秘匿・レダクション・公開可否)SQL" },
	{ R"SQL(workflow)SQL", R"SQL(ブランチ/PR/worktree 等の作業手順)SQL" },
	{ R"SQL(general)SQL", R"SQL(上記に収まらないもの (既定))SQL" },
} };

void up(lapilli::sqlite::Database& database) {
	database.exec(R"SQL(
      CREATE TABLE IF NOT EXISTS card_categories (
        name TEXT PRIMARY KEY CHECK (length(trim(name)) > 0),
        description TEXT NOT NULL CHECK (length(trim(description)) > 0),
        created_at INTEGER NOT NULL
      );

      CREATE TABLE IF NOT EXISTS clone_card_revisions (
        id TEXT PRIMARY KEY,
        card_id TEXT NOT NULL,
        changed_fields TEXT NOT NULL CHECK (
          json_valid(changed_fields) AND json_type(changed_fields) = 'array'
        ),
        changed_by TEXT NOT NULL CHECK (changed_by IN ('ui', 'api', 'cli')),
        changed_at INTEGER NOT NULL
      );
      CREATE INDEX IF NOT EXISTS idx_clone_card_revisions_card_id
        ON clone_card_revisions(card_id);
    )SQL");

	//SQLite に ADD COLUMN IF NOT EXISTS は無いので手で冪等にする
	if (!has_column(database, "clone_cards", "category")) {
		database.exec(R"SQL(ALTER TABLE clone_cards ADD COLUMN category TEXT NULL)SQL");
	}
	database.exec(R"SQL(CREATE INDEX IF NOT EXISTS idx_clone_cards_category ON clone_cards(category))SQL");

	database.exec(R"SQL(
      CREATE TRIGGER IF NOT EXISTS trg_clone_cards_category_insert
      BEFORE INSERT ON clone_cards
      WHEN NEW.category IS NOT NULL
        AND NOT EXISTS (SELECT 1 FROM card_categories WHERE name = NEW.category)
      BEGIN
        SELECT RAISE(ABORT, 'clone_cards.category must exist in card_categories');
      END;

      CREATE TRIGGER IF NOT EXISTS trg_clone_cards_category_update
      BEFORE UPDATE OF category ON clone_cards
      WHEN NEW.category IS NOT NULL
        AND NOT EXISTS (SELECT 1 FROM card_categories WHERE name = NEW.category)
      BEGIN
        SELECT RAISE(ABORT, 'clone_cards.category must exist in card_categories');
      END;
    )SQL");

	auto seed = database.prepare(R"SQL(INSERT OR IGNORE INTO card_categories(name, description, created_at) VALUES (?, ?, ?))SQL");
	const auto now = now_ms();
	for (const auto& [name, description] : SEED_CATEGORIES) {
		seed.bind_all(name, description, now).run();
	}
}

}

Migration category_cards_migration() {
	return { 3, R"SQL(card categories, clone_cards.category, and card revisions)SQL", false, &up };
}

}
