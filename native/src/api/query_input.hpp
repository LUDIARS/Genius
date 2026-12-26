// Domain: http-api
#pragma once
//検索の入力の検査。HTTP の口とサービス間の口が同じものを使う
#include <vector>

#include "api/input_reader.hpp"
#include "api/services.hpp"
#include "query/query_types.hpp"

namespace gn::api {

//誤りは reader に積む。読めなかった項目は既定の値のまま返る
query::QueryInput read_query_input(InputReader& reader, const json::Value& value);
//統制語彙に無いカテゴリがあれば ApiInputError
void assert_query_categories(const CategoriesApi& categories, const std::vector<query::QueryInput>& inputs);

}
