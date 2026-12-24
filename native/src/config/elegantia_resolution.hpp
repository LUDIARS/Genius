// Domain: configuration
#pragma once
//genius.config.json の elegantia 節を、送り先 URL まで解決する (src/config/elegantia-resolution.ts の移植)
//  ポートの正本は Elegantia リポの Excubitor catalog 断片なので、config には番号を書かせず catalog から読む。
//  catalogPath 省略時は <config のあるディレクトリ>/../Elegantia/excubitor.catalog.yaml。
//  有効なのに catalog が読めない・Elegantia のエントリが無いときは ConfigError (無言で連携を止めない)
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "config/types.hpp"

namespace gn::config {

//Excubitor catalog 上の Elegantia のサービスコード (Elegantia API 契約)
inline constexpr std::string_view ELEGANTIA_SERVICE_CODE = "elegantia";

struct RawElegantiaConfig {
	bool enabled = false;
	std::optional<std::string> catalog_path;
	double threshold = 0;
	std::int64_t timeout_ms = 0;
	std::int64_t max_per_run = 0;
};

ElegantiaConfig resolve_elegantia_config(const RawElegantiaConfig& raw, const std::string& config_path);

}
