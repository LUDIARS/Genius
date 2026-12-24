// Domain: cards-store
#pragma once
//clone_cards の読み書きの PostgreSQL 版 (cards/card_repository の SQLite 版と同じ約束・同じ規則、PG-b)
//  - 検証・整形・置き換えの鎖の検査は cards/card_rules (SQLite 版と同じもの)
//  - 1 つの pg::Session (= 1 本の接続) の上で動く。複数の repository をまたぐトランザクションは Session::transaction で包む
//  - SQLite 版と同じ結果にするための写し方:
//    - 文字列の並べ替え・比較 (id のページ送り・id の後ろの並び) は COLLATE "C" (SQLite の BINARY と同じバイト順)
//    - 本文の検索は SQLite の LIKE と同じ: ASCII だけ大文字小文字を区別せず、% と _ は wildcard、escape 文字なし
//    - write_version() は v14 の genius_write_versions (別接続の commit も、0 行の UPDATE は数えない)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "cards/card_rules.hpp"
#include "clock/now_ms.hpp"
#include "domain/card.hpp"
#include "ids/ulid.hpp"
#include "pg/session.hpp"

namespace gn::cards {

struct PgCardRepositoryOptions {
	ids::IdFactory id_factory;	//空なら ULID
	clock::Clock clock;			//空なら now_ms
};

class PgCardRepository {
public:
	explicit PgCardRepository(pg::Session& session, PgCardRepositoryOptions options = {});

	//@implements SPEC-GENIUS-CARD-GROUP-CACHE
	std::string write_version();

	domain::CloneCard prepare_create(const domain::CreateCardInput& input);
	domain::CloneCard create(const domain::CreateCardInput& input);
	void insert(const domain::CloneCard& card);
	//保存済みのカードを更新する。discard の列は UPDATE に含めない。無ければ std::runtime_error
	void save(const domain::CloneCard& card);

	//@implements SPEC-GENIUS-CARD-FEEDBACK-ARCHIVE
	bool archive_by_feedback(const std::string& id);
	std::optional<std::int64_t> feedback_reset_at(const std::string& id);
	bool is_archived_by_feedback(const std::string& id);
	void clear_feedback_archive(const std::string& id);

	std::optional<domain::CloneCard> get_by_id(const std::string& id);
	domain::CloneCard require_by_id(const std::string& id);	//無ければ std::runtime_error
	//行を FOR UPDATE で押さえて読む (transaction の中で使う。SQLite 版の BEGIN IMMEDIATE に当たる、同じカードへの書き込みを順に並べる)
	std::optional<domain::CloneCard> get_by_id_for_update(const std::string& id);

	domain::CloneCard prepare_patch(const domain::CloneCard& card, const domain::CardPatch& patch);
	domain::CloneCard update(const std::string& id, const domain::CardPatch& patch);

	std::vector<domain::CloneCard> list(const CardListFilters& filters = {});
	std::vector<domain::CloneCard> list_superseded_by_card_id(const std::string& id);
	std::vector<domain::CloneCard> list_page_after_id(const std::optional<std::string>& after_id, std::int64_t limit);
	std::int64_t count(const CardCountOptions& options = {});

private:
	SupersededByLookup superseded_by_lookup();

	pg::Session& session_;
	ids::IdFactory id_factory_;
	clock::Clock clock_;
};

}
