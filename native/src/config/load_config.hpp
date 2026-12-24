// Domain: configuration
#pragma once
//genius.config.json を読み、環境変数で上書きし、検証して解決する (src/config/load-config.ts の移植)
//  - ファイルが無ければ、example からコピーする手順を添えて ConfigError (既定値で動かさない)
//  - dataDir と sources の相対パスは config のあるディレクトリから解決する
//  - 埋め込み・Memoria・Concordia の URL は loopback だけを受ける (センシティブなテキストを外へ出さない)
//  - Elegantia の送り先は Excubitor catalog から解決する (ポートを config に書かせない)
#include <optional>
#include <string>

#include "config/environment.hpp"
#include "config/types.hpp"

namespace gn::config {

struct LoadConfigOptions {
	std::optional<std::string> cwd;			//無ければカレントディレクトリ
	std::optional<std::string> config_path;	//無ければ <cwd>/genius.config.json
	EnvironmentLookup environment;			//空ならプロセスの環境変数
};

LoadedGeniusConfig load_config(const LoadConfigOptions& options = {});

}
