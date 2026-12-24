// Domain: cli-and-eval
#pragma once
//見えないはずのカードへ評価が来たときの拒否 (src/feedback/feedback-service.ts の CardFeedbackNotAllowedError の移植)
//  public のカードしか見せていない経路 (MCP) へ sensitive の id が来たら、黙って受けずにこれを投げる
#include <stdexcept>
#include <string>

namespace gn::feedback {

class CardFeedbackNotAllowedError : public std::runtime_error {
public:
	explicit CardFeedbackNotAllowedError(const std::string& card_id) : std::runtime_error("Card is not visible to this caller: " + card_id) {}
};

}
