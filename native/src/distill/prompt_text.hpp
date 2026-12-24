// Domain: distillation
#pragma once
//backend へ渡す prompt を 1 つの文字列にする
//  Node 版は transcript を流したまま子プロセスの stdin や HTTP の本文へ書く。C++ 版は lapilli::process と portus::fetch が
//  文字列を受けるので、渡す直前に組み立てる。外から増える入力なので上限を置く (超えたら DistillationBackendError)。
//  上限は claude -p / Ollama の文脈に入る大きさよりずっと大きく、届くのは壊れた入力だけ
#include <cstddef>
#include <string>

#include "distill/distill_llm.hpp"

namespace gn::distill {

inline constexpr std::size_t MAX_PROMPT_BYTES = 64u << 20;

//流している途中の失敗 (壊れた JSONL など) はそのまま投げる (backend が自分の文面で包む)
std::string materialize_prompt(const PromptContent& prompt, std::size_t max_bytes = MAX_PROMPT_BYTES);

}
