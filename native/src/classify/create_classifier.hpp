// Domain: distillation
#pragma once
//判定の backend を組む (src/classify/create-classifier.ts の移植)
//  C++ 版はローカルのテキスト LLM だけを持つ。設定が jev を選んでいれば、黙ってローカルへ切り替えずに
//  起動を止める (Jev は使わないと決めた。spec/plan/cpp-port.md の 8 の 10)
#include <memory>

#include "classify/classifier.hpp"
#include "config/types.hpp"
#include "distill/distill_llm.hpp"

namespace gn::classify {

//classifier.backend が "distill-llm" 以外なら config::ConfigError。llm は分類器より長く生きること
std::unique_ptr<Classifier> create_classifier(const config::LoadedGeniusConfig& config, distill::DistillLlm& llm);

}
