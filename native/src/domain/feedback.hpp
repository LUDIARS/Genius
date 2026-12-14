#pragma once
//カード評価の統制語彙と上限 (src/domain/feedback.ts)。migration 008 の CHECK もここを正本にする
#include <array>
#include <cstddef>
#include <string_view>

namespace gn::domain {

inline constexpr std::array<std::string_view, 4> CARD_FEEDBACK_RATINGS = { "great", "good", "poor", "not-in-case" };

inline constexpr std::size_t MAX_FEEDBACK_NOTE_LENGTH = 4'096;
inline constexpr std::size_t MAX_FEEDBACK_SOURCE_LENGTH = 256;

}
