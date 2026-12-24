// Domain: cards-store
#pragma once
//discard 済みカードへの評価・成果・席の書き込みの拒否 (src/cards/card-discarded-error.ts の移植)
//  discard 済みは人間の判断を持たない材料なので、評価や成果を積むと学習経路へ戻ってしまう。
//  黙って受けずに型で分け、HTTP では 409 にする (W5)
#include <stdexcept>
#include <string>

namespace gn::cards {

class CardDiscardedError : public std::runtime_error {
public:
	explicit CardDiscardedError(const std::string& card_id)
		: std::runtime_error("Card is discarded and accepts no feedback, outcome, or seat decision: " + card_id) {}
};

}
