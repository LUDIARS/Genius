// Domain: active-questioning
#pragma once
//判定・質問の生成へ渡すカードの根拠 (src/questions/gap-repository.ts の publicCardEvidence の移植)
//  欄の射影であって sensitive なカードを除くものではない。外へ出してよいかは呼び出し側が disclosure で決める。
//  並びは Node 版の JSON.stringify と同じ (id・domain・visibility・category・situation・judgment・rationale・tags・confidence)
#include "domain/card.hpp"
#include "json/value.hpp"

namespace gn::questions {

json::Value public_card_evidence(const domain::CloneCard& card);

}
