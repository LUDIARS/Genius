// Domain: active-questioning
#pragma once
//回答の処理が使うカードの書き込みの口 (src/questions/question-answer-service.ts の QuestionCardService)
//  実体はカードの service (W4b-4)。テストでは記録するだけの偽物を渡す
#include <optional>
#include <string>

#include "domain/card.hpp"

namespace gn::questions {

class QuestionCardPort {
public:
	virtual ~QuestionCardPort() = default;
	virtual domain::CloneCard create(const domain::CreateCardInput& input) = 0;
	virtual std::optional<domain::CloneCard> get(const std::string& id) = 0;
	//無ければ std::nullopt。changed_by は CARD_CHANGE_ORIGINS
	virtual std::optional<domain::CloneCard> patch(const std::string& id, const domain::CardPatch& patch, const std::string& changed_by) = 0;
};

}
