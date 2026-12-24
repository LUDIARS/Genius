// Domain: elegantia-route
#pragma once
//判断カードを Elegantia のアンチパターンの項目へ写す (src/elegantia/antipattern-payload.ts)
//  LLM で書き直さず決定的に写す: 送る文面は public の判定を通ったカード本文そのものに限り、新しい文面を公開面へ出さない。
//  カードの source_ref は取り込み元の文書の場所 (ローカルのパス由来) なので載せない。計測の指標 (augur) は Genius が
//  推測で作らない (指標を持つ項目は Elegantia のカタログ側で定義する) ので、本文では常に null
#include <string>
#include <string_view>
#include <vector>

#include "domain/card.hpp"
#include "json/value.hpp"

namespace gn::elegantia {

//POST /api/antipatterns の body (Elegantia の API 契約)。augur は常に null なので持たない
struct ElegantiaAntipatternInput {
	std::string source_ref;
	std::string title;
	std::string summary;
	std::vector<std::string> detect;
	std::string fix;
	std::vector<std::string> tags;

	bool operator==(const ElegantiaAntipatternInput&) const = default;
};

//Elegantia 側の冪等キー。カード id だけで決まり、取り込み元の場所を含まない
std::string elegantia_source_ref(std::string_view card_id);

ElegantiaAntipatternInput to_elegantia_antipattern(const domain::CloneCard& card);

//送る JSON (key の並びは TS 版と同じ: sourceRef・title・summary・detect・fix・tags・augur)
json::Value antipattern_payload_json(const ElegantiaAntipatternInput& input);

}
