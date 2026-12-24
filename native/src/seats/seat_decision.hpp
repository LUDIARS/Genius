// Domain: judgment-outcome
#pragma once
//席の提案に人間の確定 / 却下を当てる規則 (src/seats/seat-decision.ts、spec/feature/judgment-outcome.md §4.3)
//  確定・却下できるのは proposed の提案だけ (二重確定で人の判断を上書きしない)
//  confirm で seat を渡せば提案と違う席で確定できる。省略時は提案どおり。seat = null は「どの席にも当たらない」を人間が認めたこと
//  reject は席を付けない。カードは次回の提案の対象にも戻らない (同じ提案を繰り返さない)
#include <expected>
#include <optional>
#include <string>

#include "domain/seat.hpp"

namespace gn::seats {

//確定の操作を当てた結果。card_seat がカードに付く席 (null = 席を付けない)
struct SeatDecisionPlan {
	std::string status;	//"confirmed" | "rejected"
	std::optional<std::string> decided_seat;
	std::optional<std::string> card_seat;

	bool operator==(const SeatDecisionPlan&) const = default;
};

//当てられないとき (確定済みの提案) は理由を unexpected で返す
std::expected<SeatDecisionPlan, std::string> plan_seat_decision(const domain::SeatProposal& proposal, const domain::SeatDecision& decision);

}
