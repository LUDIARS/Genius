// Domain: native-foundation
#pragma once
//運用者に見せる警告の受け口 (TS 版の warningSink)。既定は stderr へ 1 行ずつ書く
//  テストは差し替えて、警告に本文やバックエンドの詳細が入らないことを確かめる
#include <functional>
#include <string>

namespace gn::log {

using WarningSink = std::function<void(const std::string& message)>;

//process.stderr.write(`${message}\n`) と同じ
WarningSink stderr_warning_sink();

}
