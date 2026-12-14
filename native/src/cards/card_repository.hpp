#pragma once
//clone_cards の読み書き (src/cards/card-repository.ts の移植)
//  - 書く前に入力を検証して整える (TS の distilledCardSchema ほか)。不正は domain::ValidationError か std::invalid_argument
//  - superseded_by の鎖が循環しないこと、置き換え先が実在することを書く前に確かめる
//  - discard の列は作るときにだけ付け、save では触らない (後から外れない、§14)
//  - write_version() は、この repository の書き込み回数と SQLite の data_version の組 (別接続の commit も検知する)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <lapilli/sqlite.hpp>

#include "clock/now_ms.hpp"
#include "domain/card.hpp"
#include "ids/ulid.hpp"

namespace gn::cards {

struct CardRepositoryOptions {
	ids::IdFactory id_factory;	//空なら ULID
	clock::Clock clock;			//空なら now_ms
};

//並べ替えの列 (呼び出し側の値を SQL に入れないよう、決まった名前だけを受ける)
inline constexpr const char* CARD_SORT_FIELDS[] = { "createdAt", "confidence" };

struct CardListFilters {
	std::optional<std::string> domain;
	std::optional<std::string> visibility;
	std::optional<std::string> category;
	std::optional<std::string> tag;
	std::optional<std::string> query;
	std::int64_t limit = 100;
	std::int64_t offset = 0;
	bool include_superseded = false;
	bool include_retired = false;
	bool include_discarded = false;	//discard 済みはこれを明示したときだけ読む
	std::string sort = "createdAt";
	std::string order = "desc";
};

struct CardCountOptions {
	bool include_superseded = false;
	bool include_retired = false;
	bool include_discarded = false;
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
	std::optional<std::int64_t> next_retired_at(const domain::CloneCard& card, std::optional<bool> retired);
	void assert_supersede_chain(const std::string& card_id, const std::optional<std::string>& replacement_id);
	std::vector<domain::CloneCard> read_cards(lapilli::sqlite::Statement& statement);

	lapilli::sqlite::Database& database_;
	ids::IdFactory id_factory_;
	clock::Clock clock_;
	std::uint64_t local_write_version_ = 0;
};

}
