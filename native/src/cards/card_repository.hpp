// Domain: cards-store
#pragma once
//clone_cards の読み書き (src/cards/card-repository.ts の移植)
//  - 検証・整形・置き換えの鎖の検査は cards/card_rules (PostgreSQL 版と同じ規則)
//  - discard の列は作るときにだけ付け、save では触らない (後から外れない、§14)
//  - write_version() は、この repository の書き込み回数と SQLite の data_version の組 (別接続の commit も検知する)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <lapilli/sqlite.hpp>

#include "cards/card_rules.hpp"
#include "clock/now_ms.hpp"
#include "domain/card.hpp"
#include "ids/ulid.hpp"

namespace gn::cards {

struct CardRepositoryOptions {
	ids::IdFactory id_factory;	//空なら ULID
	clock::Clock clock;			//空なら now_ms
};

class CardRepository {
public:
	explicit CardRepository(lapilli::sqlite::Database& database, CardRepositoryOptions options = {});

	//@implements SPEC-GENIUS-CARD-GROUP-CACHE
	std::string write_version();

	domain::CloneCard prepare_create(const domain::CreateCardInput& input);
	domain::CloneCard create(const domain::CreateCardInput& input);
	void insert(const domain::CloneCard& card);
	//保存済みのカードを更新する。discard の列は UPDATE に含めない。無ければ std::runtime_error
	void save(const domain::CloneCard& card);

	//評価によるアーカイブ (spec/feature/card-feedback.md §4)。既に退役済みなら何もせず false
	//@implements SPEC-GENIUS-CARD-FEEDBACK-ARCHIVE
	bool archive_by_feedback(const std::string& id);
	std::optional<std::int64_t> feedback_reset_at(const std::string& id);
	bool is_archived_by_feedback(const std::string& id);
	//人が退役を戻したときに呼ぶ。それ以前の poor だけで落とし直されないよう基準時刻を進める
	void clear_feedback_archive(const std::string& id);

	std::optional<domain::CloneCard> get_by_id(const std::string& id);
	domain::CloneCard require_by_id(const std::string& id);	//無ければ std::runtime_error

	domain::CloneCard prepare_patch(const domain::CloneCard& card, const domain::CardPatch& patch);
	domain::CloneCard update(const std::string& id, const domain::CardPatch& patch);

	std::vector<domain::CloneCard> list(const CardListFilters& filters = {});
	std::vector<domain::CloneCard> list_superseded_by_card_id(const std::string& id);
	std::vector<domain::CloneCard> list_page_after_id(const std::optional<std::string>& after_id, std::int64_t limit);
	std::int64_t count(const CardCountOptions& options = {});

private:
	SupersededByLookup superseded_by_lookup();
	std::vector<domain::CloneCard> read_cards(lapilli::sqlite::Statement& statement);

	lapilli::sqlite::Database& database_;
	ids::IdFactory id_factory_;
	clock::Clock clock_;
	std::uint64_t local_write_version_ = 0;
};

}
