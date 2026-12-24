// Domain: distillation
#pragma once
//設定の Claude のモデル名を起動するときの名前にする (src/distill/claude-model.ts の移植)
//  役割名 (opus / sonnet / haiku / fable、"[1m]" などの文脈の大きさの接尾辞付きも) は @ludiars/one-shot の resolveModel と
//  同じに Concordia の役割表で引く (lapilli::one_shot::resolve_model)。それ以外の名前 (明示のモデル id) はそのまま
#include <string>

#include <lapilli/process.hpp>

namespace gn::distill {

//env は役割表の場所と上書き (LUDIARS_MODEL_ROLES_FILE・LUDIARS_ONESHOT_MODEL_<ROLE>) を読む環境。役割が引けなければ
//lapilli::one_shot::OneShotError
std::string resolve_claude_model(const std::string& configured_model, const lapilli::process::EnvList& env);

}
