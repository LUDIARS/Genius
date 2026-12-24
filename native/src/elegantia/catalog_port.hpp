// Domain: elegantia-route
#pragma once
//Excubitor catalog 断片 (<repo>/excubitor.catalog.yaml) から、指定 code のサービスの port を読む
//(src/elegantia/catalog-port.ts の移植)
//  ポートの正本は catalog なので Genius 側に番号を持たない (port-source-rule)。YAML 依存は持たず、
//  services: 配下の「リスト項目直下のスカラー」だけを読む限定パーサ。項目内の入れ子 (health.url 等) は
//  字下げで区別して読まない。読めない形・見つからない・重複は推測せず ConfigError で落とす
#include <string_view>

namespace gn::elegantia {

int catalog_service_port(std::string_view catalog_text, std::string_view code);

}
