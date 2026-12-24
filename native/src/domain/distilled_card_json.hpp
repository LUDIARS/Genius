// Domain: cards-store
#pragma once
//DistilledCard の JSON (distilledCardSchema の出力と同じ key の順: domain・visibility・category・situation・
//judgment・rationale・tags・confidence)。LLM へ渡すカードと内容の digest はこの並びの JSON.stringify と同じバイト列になる
#include "domain/card.hpp"
#include "json/value.hpp"

namespace gn::domain {

//category が無ければ null
json::Value distilled_card_json(const DistilledCard& card);

}
