// Domain: configuration
#pragma once
//genius.config.json (環境変数の上書き後) を検証して型付きの値にする (src/config/load-config.ts の
//configSchema の移植)
//  - 知らないキーは拒否する (zod の .strict())
//  - 省略できる節・項目は TS と同じ既定値で埋める。書かれた値の不正は既定値に戻さず落とす
//  - 文字列は前後の空白を落としてから検査する (zod の .trim())
//  - 問題はまとめて集め、"Invalid config <path>: ..." の ConfigError 1 つで報告する
//パスの解決・URL の正規化・Elegantia の解決は load_config が行う (ここでは形の検証だけ)
#include <string>

#include <portus/json.hpp>

#include "config/elegantia_resolution.hpp"
#include "config/types.hpp"

namespace gn::config {

//検証済みだが未解決の値 (dataDir・sources は書かれたまま、elegantia は catalog 未解決)
struct ParsedConfig {
	GeniusConfig config;
	RawElegantiaConfig elegantia;
};

//root はオブジェクトであること (呼び出し側で確認済み)
ParsedConfig parse_config(const portus::Json& root, const std::string& config_path);

}
