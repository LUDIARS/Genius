// Domain: cards-store
#pragma once
//「active なカード」の SQL での唯一の定義 (src/cards/active-card-sql.ts の移植)
//  カードは 3 つの独立した理由で active から外れる: 置き換え (superseded_by)・置き換え無しの退役 (retired_at)・
//  終わったセッションの未回答として捨てた (discarded_at)。条件はここにだけ書き、一覧・件数・ベクトル検索・
//  公開の書き出しはどれもここから読む (写すと、条件を足したときに 1 か所だけ取り残される)
#include <string>
#include <string_view>
#include <vector>

namespace gn::cards {

std::string not_superseded_condition(std::string_view alias = {});	//[alias.]superseded_by IS NULL
std::string not_retired_condition(std::string_view alias = {});		//[alias.]retired_at IS NULL
std::string not_discarded_condition(std::string_view alias = {});	//[alias.]discarded_at IS NULL

std::vector<std::string> active_card_conditions(std::string_view alias = {});
std::string active_card_clause(std::string_view alias = {});	//AND でつないだ 1 つの断片

}
