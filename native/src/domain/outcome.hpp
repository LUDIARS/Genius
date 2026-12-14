#pragma once
//判断の outcome の統制語彙と上限 (src/domain/outcome.ts)。migration 011 の CHECK もここを正本にする
#include <array>
#include <cstddef>
#include <string_view>

#include "domain/card.hpp"

namespace gn::domain {

inline constexpr std::array<std::string_view, 2> OUTCOME_VERDICTS = { "match", "mismatch" };
inline constexpr std::array<std::string_view, 4> OUTCOME_RECORDED_VIA = { "api", "ui", "cli", "discord" };
inline constexpr std::size_t MAX_OUTCOME_TEXT_LENGTH = MAX_CARD_TEXT_LENGTH;

}
