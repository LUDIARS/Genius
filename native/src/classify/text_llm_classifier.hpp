// Domain: distillation
#pragma once
//ローカルのテキスト LLM (claude CLI / ollama) で判定する (src/classify/text-llm-classifier.ts の移植)
//  自由文しか返らないので確率は持てない。yes/no を 1/0、ラベルの確信度を 1 として返す
//  (閾値で切る側が「確率が無い」ことを取り違えないよう、中間の値は作らない)
#include "classify/classifier.hpp"
#include "distill/distill_llm.hpp"

namespace gn::classify {

class TextLlmClassifier : public Classifier {
public:
	//llm は分類器より長く生きること
	explicit TextLlmClassifier(distill::DistillLlm& llm) : llm_(llm) {}
	//3 回続けて形の合わない出力なら distill::DistillationOutputError、backend の失敗はそのまま投げる
	NoulJudgment noul(const NoulRequest& request) override;
	//ラベルが 1 つも無ければ ClassificationError。語彙の外のラベルは既定のラベルへ丸めずに失敗にする
	ChoiceJudgment choice(const ChoiceRequest& request) override;

private:
	distill::DistillLlm& llm_;
};

}
