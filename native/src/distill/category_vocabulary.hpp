// Domain: distillation
#pragma once
//蒸留の prompt に入れるカテゴリの語彙 (src/distill/category-vocabulary.ts の移植)
//  prompts/distill.md に語彙を直に書くと card_categories 表と別の正本になり、カテゴリを足したときに黙ってずれる
//  (spec/feature/operations.md 1.1)。起動時に表から作って placeholder を置き換える
#include <string>
#include <string_view>
#include <vector>

#include "domain/category.hpp"

namespace gn::distill {

inline constexpr std::string_view CATEGORY_VOCABULARY_PLACEHOLDER = "{{category-vocabulary}}";

//"- `name` — description" を改行でつなぐ。空なら std::invalid_argument
std::string render_category_vocabulary(const std::vector<domain::CardCategory>& categories);
//template の placeholder をすべて語彙に置き換える。placeholder が無ければ std::invalid_argument
std::string render_distill_prompt(std::string_view prompt_template, const std::vector<domain::CardCategory>& categories);
//categoryEnumSchema の前提 (語彙が空でなく、空白だけの名前を持たない)。外れたら std::invalid_argument
void require_category_names(const std::vector<std::string>& names);

}
