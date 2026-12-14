#pragma once
//カードの上限値 (src/domain/card.ts のうち、W1a で要る定数だけ。カードの型と検証は W1 の後半で移す)
#include <cstddef>

namespace gn::domain {

inline constexpr std::size_t MAX_CARD_TEXT_LENGTH = 16'384;
//decided_by / answered_by / recorded_by などの判断者 ID の長さの上限 (decisionAuthorSchema と対)
inline constexpr std::size_t MAX_DECISION_AUTHOR_LENGTH = 64;

}
