#pragma once
//判断の席と、席の提案の状態 (src/domain/seat.ts)。migration 011 の CHECK もここを正本にする
#include <array>
#include <string_view>

namespace gn::domain {

inline constexpr std::array<std::string_view, 9> JUDGMENT_SEATS = {
	"quality", "team", "pm", "adjuster", "engagement", "po", "ad", "architecture", "devops",
};

inline constexpr std::array<std::string_view, 3> SEAT_PROPOSAL_STATUSES = { "proposed", "confirmed", "rejected" };

}
