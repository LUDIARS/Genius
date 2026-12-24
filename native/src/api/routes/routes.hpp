// Domain: http-api
#pragma once
//経路の登録 (src/api/routes/*.ts)。services は経路が生きている間共有する
#include <memory>

#include "api/router.hpp"
#include "api/services.hpp"

namespace gn::api {

using SharedServices = std::shared_ptr<const ApiServices>;

void register_health_routes(ApiRouter& router, const SharedServices& services);
void register_query_routes(ApiRouter& router, const SharedServices& services);
void register_card_routes(ApiRouter& router, const SharedServices& services);
void register_feedback_routes(ApiRouter& router, const SharedServices& services);
void register_outcome_routes(ApiRouter& router, const SharedServices& services);
void register_outcome_proposal_routes(ApiRouter& router, const SharedServices& services);
void register_seat_routes(ApiRouter& router, const SharedServices& services);
void register_category_routes(ApiRouter& router, const SharedServices& services);
void register_ingest_routes(ApiRouter& router, const SharedServices& services);
void register_stats_routes(ApiRouter& router, const SharedServices& services);
void register_question_routes(ApiRouter& router, const SharedServices& services);

//統制語彙に無いカテゴリは ApiInputError ("Unknown categories: …")。同じ名前は 1 回だけ調べる
void assert_known_categories(const CategoriesApi& categories, const std::vector<std::string>& names);

}
