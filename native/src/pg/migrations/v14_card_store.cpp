// Domain: persistence-schema
//PostgreSQL 版の v14: カードの repository (PG-b) を SQLite 版と同じに動かすための足し分。PostgreSQL 版だけの版
//  - 書き込み版: SQLite 版は PRAGMA data_version で別接続の commit も知る。PostgreSQL には無いので、
//    clone_cards が変わるたびに (行ごと・TRUNCATE) 数を 1 進める表を持つ。0 行の UPDATE では進めない
//  - 改訂の記録順: SQLite 版は同じミリ秒の中を rowid で並べる。PostgreSQL には無いので、挿入順の連番の列を足す
//  - カテゴリの初期の語彙: SQLite 版の migration 3・9 が入れる 9 件。基準 (v13) は表しか作らないので、新しく作った
//    DB でも語彙があるようにここで入れる (既にあれば触らない。W6 で SQLite から移した値はそのまま残る)
#include "pg/migrations/migrations.hpp"

#include <array>
#include <string_view>

namespace gn::pg {
namespace {

constexpr std::array<std::string_view, 9> STATEMENTS{
	R"(CREATE TABLE genius_write_versions (
		name TEXT PRIMARY KEY,
		version BIGINT NOT NULL CHECK (version >= 0)
	))",
	"INSERT INTO genius_write_versions(name, version) VALUES ('clone_cards', 0)",
	//search_path を作ったときのものに固定する (呼び出した側の search_path で別の表を進めない)
	R"(CREATE FUNCTION genius_bump_clone_cards_version() RETURNS trigger LANGUAGE plpgsql SET search_path FROM CURRENT AS $$
	BEGIN
		UPDATE genius_write_versions SET version = version + 1 WHERE name = 'clone_cards';
		RETURN NULL;
	END
	$$)",
	R"(CREATE TRIGGER clone_cards_write_version_rows AFTER INSERT OR UPDATE OR DELETE ON clone_cards
		FOR EACH ROW EXECUTE FUNCTION genius_bump_clone_cards_version())",
	R"(CREATE TRIGGER clone_cards_write_version_truncate AFTER TRUNCATE ON clone_cards
		FOR EACH STATEMENT EXECUTE FUNCTION genius_bump_clone_cards_version())",

	//既にある行には今の物理的な順で番号が振られる (v13 の PostgreSQL の DB は W6 の移行の前には使っていない)
	"ALTER TABLE clone_card_revisions ADD COLUMN seq BIGINT GENERATED ALWAYS AS IDENTITY",
	"CREATE INDEX idx_clone_card_revisions_card_order ON clone_card_revisions(card_id, changed_at, seq)",

	R"(INSERT INTO card_categories(name, description, created_at)
	SELECT seed.name, seed.description, (extract(epoch FROM clock_timestamp()) * 1000)::bigint
	  FROM (VALUES
		('impl-design', '実装・設計判断'),
		('review', 'レビュー観点・指摘基準'),
		('ops-lifecycle', 'サービス起動・再起動・デプロイ判断'),
		('delegation', 'Codex/Claude 委託の切り方・検証'),
		('writing', '記事・文体・対外表現'),
		('data-privacy', '秘匿・レダクション・公開可否'),
		('workflow', 'ブランチ/PR/worktree 等の作業手順'),
		('general', '上記に収まらないもの (既定)')
	  ) AS seed(name, description)
	ON CONFLICT (name) DO NOTHING)",
	R"(INSERT INTO card_categories(name, description, created_at)
	VALUES ('issue-discovery', '課題発見判断 — 問題の上流原因の指摘・将来リスクの提起・課題の起案',
		(extract(epoch FROM clock_timestamp()) * 1000)::bigint)
	ON CONFLICT (name) DO NOTHING)",
};

}

const PgMigration& v14_card_store() {
	static const PgMigration migration{ 14, "card_store_write_versions_revision_order_category_seed", STATEMENTS };
	return migration;
}

}
