// Domain: cards-store
#pragma once
//カードの読み書きの規則のうち、DB に依らない部分 (SQLite 版と PostgreSQL 版の repository が同じものを使う)
//  - 入力の検証と整形 (TS の distilledCardSchema ほか)。不正は domain::ValidationError か std::invalid_argument
//  - 一覧の絞り込みの値の検証、並べ替えの列の決まった名前への写し
//  - 退役の時刻の決め方、置き換えの鎖の検査 (読み方は呼び出し側が渡す)
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "clock/now_ms.hpp"
#include "domain/card.hpp"
#include "ids/ulid.hpp"

namespace gn::cards {

inline constexpr std::int64_t MAX_SAFE_INTEGER = 9007199254740991LL;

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

//検証して整えた一覧の条件。値は SQL に埋めず、どれも bind する
struct CheckedListFilters {
	std::optional<std::string> domain;
	std::optional<std::string> visibility;
	std::optional<std::string> category;
	std::optional<std::string> tag;
	std::optional<std::string> query;	//前後の空白を除いた検索語 (LIKE の % は付けていない)
	std::string order_by;				//"created_at DESC, id DESC" など。決まった列名だけからできている
};

void assert_pagination_integer(std::int64_t value, const char* name, std::int64_t minimum);
//limit / offset・並べ替え・各条件の値を確かめる。不正は std::invalid_argument か domain::ValidationError
CheckedListFilters check_list_filters(const CardListFilters& filters);
//並べ替えの列から ORDER BY を組み立てる。列が重なってもページが揺れないよう id を後ろに足す。
//id_suffix は id の後ろに付ける文字列 (PostgreSQL 版はバイト順にするため ` COLLATE "C"`)
std::string build_order_by(const std::string& sort, const std::string& order, const std::string& id_suffix = {});

//作る前の入力を整えてカードの形にする。Node 版と同じ順: 入力の検証 → 時計 → id
domain::CloneCard build_new_card(const domain::CreateCardInput& input, const ids::IdFactory& id_factory, const clock::Clock& clock);
//保存する前のカード全体を確かめて整える (置き換えの鎖の検査は別)
domain::CloneCard check_clone_card(const domain::CloneCard& card);
//退役の意図から保存する時刻を決める。退役済みをもう一度退役させても最初の時刻を保ち、戻すと消す。
//時計は新しく退役させるときだけ引く
std::optional<std::int64_t> next_retired_at(const domain::CloneCard& card, std::optional<bool> retired, const clock::Clock& clock);

//置き換え先の superseded_by を読む口。カードが無ければ nullopt、あれば (その superseded_by) を返す
using SupersededByLookup = std::function<std::optional<std::optional<std::string>>(const std::string& id)>;
//card_id の置き換え先をたどり、循環・実在しない置き換え先を std::invalid_argument で断る
void assert_supersede_chain(const std::string& card_id, const std::optional<std::string>& replacement_id, const SupersededByLookup& lookup);

//PATCH を当てたカードを作る (保存は呼び出し側)。検査と時計は Node 版と同じ順: 本文の検証 → 置き換えの鎖 →
//退役の時刻 (新しく退役させるときだけ時計を 1 回) → updated_at (時計を 1 回)
domain::CloneCard apply_card_patch(const domain::CloneCard& card, const domain::CardPatch& patch, const SupersededByLookup& lookup,
	const clock::Clock& clock);

}
