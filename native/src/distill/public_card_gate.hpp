// Domain: distillation
#pragma once
//公開してよいカードかの 2 度目の確認 (src/distill/public-card-gate.ts の移植)
//  public のカードだけを LLM の sensitive-check に通し、sensitive と言われたら sensitive に落とす。
//  確認が失敗したとき (backend の不調・3 回続けて不正な出力) も sensitive に落とす (公開の側へは倒さない)
#include "distill/distill_llm.hpp"
#include "domain/card.hpp"
#include "log/warning_sink.hpp"

namespace gn::distill {

class PublicCardGate {
public:
	virtual ~PublicCardGate() = default;
	//カードの形が不正なら domain::ValidationError (確認の失敗とは別に、そのまま投げる)
	virtual domain::DistilledCard check(const domain::DistilledCard& card) = 0;
};

class LlmPublicCardGate : public PublicCardGate {
public:
	//llm は gate より長く生きること
	explicit LlmPublicCardGate(DistillLlm& llm, log::WarningSink warning_sink = log::stderr_warning_sink());
	domain::DistilledCard check(const domain::DistilledCard& card) override;

private:
	DistillLlm& llm_;
	log::WarningSink warning_sink_;
};

}
