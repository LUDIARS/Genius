// Domain: elegantia-route
#pragma once
//Elegantia 連携を組み立てる (src/runtime/create-runtime.ts の createElegantiaRoute の移植、spec/feature/elegantia-route.md)
//  無効は許すが黙らない: 品質基準のカードが Elegantia に届かない状態を起動のログから読めるように 1 行出して nullptr を返す
#include <memory>

#include "config/types.hpp"
#include "elegantia/quality_router.hpp"
#include "net/fetch.hpp"

namespace gn::elegantia {

//設定から決まらない部分
struct ElegantiaRouteWiring {
	std::function<std::optional<domain::CloneCard>(const std::string& id)> card_by_id;
	ElegantiaOutbox& outbox;
	classify::Classifier& classifier;
	net::Fetch fetch{};	//Elegantia への HTTP。空なら portus::fetch
	log::WarningSink warning_sink;	//空なら stderr
};

//elegantia.baseUrl が loopback でなければ config::ConfigError
std::unique_ptr<ElegantiaQualityRouter> create_elegantia_route(const config::GeniusConfig& config, ElegantiaRouteWiring wiring);

}
