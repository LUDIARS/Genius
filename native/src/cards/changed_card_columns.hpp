// Domain: cards-store
#pragma once
//2 つの状態のカードで値の違う clone_cards の列の名前 (src/services/card-service.ts の changedCardColumns)
//  名前だけを返す。改訂の記録にカードの本文を残さない (spec/feature/operations.md §2)
#include <string>
#include <vector>

#include "domain/card.hpp"

namespace gn::cards {

std::vector<std::string> changed_card_columns(const domain::CloneCard& before, const domain::CloneCard& after);

}
