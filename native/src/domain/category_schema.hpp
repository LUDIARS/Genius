// Domain: cards-store
#pragma once
//カテゴリの形の検証 (categoryNameSchema / categoryDescriptionSchema)。語彙に入っているかは見ない
#include <string>
#include <string_view>

namespace gn::domain {

std::string parse_category_name(std::string_view value);
std::string parse_category_description(std::string_view value);

}
