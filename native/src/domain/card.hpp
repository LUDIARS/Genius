// Domain: cards-store
#pragma once
//カードの型と上限値 (src/domain/card.ts の移植)。検証は card_schema.hpp
//  domain / visibility などの統制語彙は文字列のまま持つ (DB・HTTP の値と同じ綴り)。値の検査は card_schema が行う
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gn::domain {

inline constexpr std::size_t MAX_CARD_TEXT_LENGTH = 16'384;
inline constexpr std::size_t MAX_CARD_TAG_LENGTH = 128;
inline constexpr std::size_t MAX_CARD_TAG_COUNT = 32;
//decided_by / answered_by / recorded_by などの判断者 ID の長さの上限 (decisionAuthorSchema と対)
inline constexpr std::size_t MAX_DECISION_AUTHOR_LENGTH = 64;

inline constexpr std::array<std::string_view, 2> CARD_DOMAINS{ "work", "hobby" };
inline constexpr std::array<std::string_view, 2> CARD_VISIBILITIES{ "public", "sensitive" };
//カード改訂の記録に残す呼び出し元 (認証は無い)。cardChangeOriginSchema
inline constexpr std::array<std::string_view, 3> CARD_CHANGE_ORIGINS{ "ui", "api", "cli" };

//蒸留の結果 (DistilledCard)
struct DistilledCard {
	std::string domain;
	std::string visibility;
	//形だけを検査する。統制語彙に入っているかは card_categories (DB のトリガと API) が見る
	std::optional<std::string> category;
	std::string situation;
	std::string judgment;
	std::string rationale;
	std::vector<std::string> tags;
	double confidence = 0;

	bool operator==(const DistilledCard&) const = default;
};

struct CloneCard : DistilledCard {
	std::string id;
	std::string source_ref;
	int source_tier = 1;	//1 | 2
	//最終判断者 (Discord user id 等)。null = 判断者不明
	std::optional<std::string> decided_by;
	std::optional<std::string> superseded_by;
	//置き換え無しで退役させた時刻 (epoch ms)。superseded_by とは独立に、どちらでも active から外れる
	std::optional<std::int64_t> retired_at;
	//終わったセッションの未回答の判断として捨てた時刻。作るときだけ付き、後から外れない (discard_reason と対)
	std::optional<std::int64_t> discarded_at;
	std::optional<std::string> discard_reason;
	std::int64_t created_at = 0;
	std::int64_t updated_at = 0;

	bool operator==(const CloneCard&) const = default;
};

struct ScoredCloneCard : CloneCard {
	double score = 0;
};

struct CreateCardInput : DistilledCard {
	std::string source_ref;
	int source_tier = 1;
	std::optional<std::string> decided_by;		//省略 = 判断者不明 (null)
	std::optional<std::string> discard_reason;	//省略 = active。時刻は repository の時計で付ける
};

//PATCH の中身。省略は「変えない」。null を取る項目 (category・superseded_by) は optional の入れ子で
//「省略」と「null にする」を分ける
struct CardPatch {
	std::optional<std::string> domain;
	std::optional<std::string> visibility;
	std::optional<std::optional<std::string>> category;
	std::optional<std::string> situation;
	std::optional<std::string> judgment;
	std::optional<std::string> rationale;
	std::optional<std::vector<std::string>> tags;
	std::optional<double> confidence;
	std::optional<std::optional<std::string>> superseded_by;
	//退役 (true) / 戻す (false)。時刻は repository の時計が付ける (呼び出し側は遡らせられない)
	std::optional<bool> retired;
};

//埋め込みに使う本文 (situation \n judgment \n rationale)
std::string card_embedding_text(const DistilledCard& card);

}
