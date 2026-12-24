// Domain: cards-store
#pragma once
//カテゴリの型と上限値 (src/domain/category.ts の移植)
//  統制語彙そのものは card_categories 表が正本。ここに名前の一覧は持たない
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace gn::domain {

inline constexpr std::size_t MAX_CATEGORY_NAME_LENGTH = 64;
inline constexpr std::size_t MAX_CATEGORY_DESCRIPTION_LENGTH = 500;

//分類器が決められなかったときのカテゴリ (migration 003 が入れる)
inline constexpr std::string_view FALLBACK_CATEGORY = "general";

struct CardCategory {
	std::string name;
	std::string description;
	std::int64_t created_at = 0;

	bool operator==(const CardCategory&) const = default;
};

struct CreateCategoryInput {
	std::string name;
	std::string description;
};

}
