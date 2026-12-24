// Domain: distillation
#pragma once
//設定から蒸留の LLM の backend を選ぶ (src/distill/create-distill-llm.ts の移植)
//  "ollama" ならローカルの Ollama (埋め込みと同じ baseUrl)、それ以外 (設定の検証で "claude-cli" だけ) は claude CLI
#include <memory>

#include "config/types.hpp"
#include "distill/distill_llm.hpp"

namespace gn::distill {

std::unique_ptr<DistillLlm> create_distill_llm(const config::LoadedGeniusConfig& config);

}
