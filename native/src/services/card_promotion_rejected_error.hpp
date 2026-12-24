// Domain: cards-store
#pragma once
//sensitive → public の昇格を公開の確認が断った (src/services/card-service.ts の CardPromotionRejectedError)
//  黙って sensitive のまま保存せずに断る。呼び出し側が「公開された」と取り違えないように (spec/feature/operations.md §2)
#include <stdexcept>
#include <string>

namespace gn::services {

class CardPromotionRejectedError : public std::runtime_error {
public:
	explicit CardPromotionRejectedError(const std::string& card_id)
		: std::runtime_error("Card " + card_id + " cannot be promoted to public: the sensitive check rejected it") {}
};

}
