// Domain: elegantia-route
#pragma once
//Elegantia へ判定・送信してよいカードか (src/elegantia/quality-route-eligibility.ts)
//  Elegantia は公開の読み取り面 (GET /api/antipatterns) を持つので、public 以外のカードは判定 (外部の判定 backend を含む)
//  にも送信にも乗せない。supersede / retire 済み・discard 済み (spec/feature/operations.md §14) のカードは Genius の上でも
//  有効な判断ではないので送らない
#include "domain/card.hpp"

namespace gn::elegantia {

bool quality_route_eligible(const domain::CloneCard& card);

}
