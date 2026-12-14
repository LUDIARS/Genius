#pragma once
//discard の理由 (src/domain/discard.ts)。migration 013 の CHECK もここを正本にする
#include <array>
#include <string_view>

namespace gn::domain {

inline constexpr std::array<std::string_view, 1> DISCARD_REASONS = { "ended-session" };

}
