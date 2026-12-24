// Domain: cards-store
#pragma once
//存在しないカードへの評価・成果・席の操作の拒否 (src/feedback/feedback-service.ts の CardNotFoundError の移植)
//  HTTP では 404 にしたいので、他の失敗と型で分ける (W5)
#include <stdexcept>
#include <string>

namespace gn::cards {

class CardNotFoundError : public std::runtime_error {
public:
	explicit CardNotFoundError(const std::string& card_id) : std::runtime_error("Card not found: " + card_id) {}
};

}
