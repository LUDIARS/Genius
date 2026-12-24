// Domain: distillation
#pragma once
//蒸留のパイプラインが自分で組み立てた「管理された文面」を持つエラー (src/distill/distill-errors.ts の移植)
//  失敗の分類はこの文面を ingest_failures や通知へ (切り詰めて) そのまま写してよい。
//  文書の本文や LLM の出力をそのまま文面に入れないのが投げる側の約束 (spec/feature/operations.md §4)
#include <stdexcept>
#include <string>

namespace gn::distill {

//LLM の backend (claude-cli / ollama) の呼び出しの失敗 (終了コード・HTTP の status など)
class DistillationBackendError : public std::runtime_error {
public:
	explicit DistillationBackendError(const std::string& message) : std::runtime_error(message) {}
};

//LLM の出力から JSON を取り出せない・検証に通らない。文面は試行ごとの短い要約 (エラーの名前と位置・
//スキーマの問題の code と path) だけで、出力の断片は入れない
class DistillationOutputError : public std::runtime_error {
public:
	explicit DistillationOutputError(const std::string& message) : std::runtime_error(message) {}
};

}
