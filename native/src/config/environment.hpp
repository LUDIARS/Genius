// Domain: configuration
#pragma once
//環境変数の読み口。テストでは固定の表を渡し、本番ではプロセスの環境変数を読む
//(Node 版の LoadConfigOptions.environment と process.env)
#include <functional>
#include <map>
#include <optional>
#include <string>

namespace gn::config {

//無い変数は std::nullopt。空文字列は「ある」(空かどうかの判定は読む側が行う)
using EnvironmentLookup = std::function<std::optional<std::string>(const std::string& name)>;

EnvironmentLookup process_environment();
EnvironmentLookup fixed_environment(std::map<std::string, std::string> values);

}
