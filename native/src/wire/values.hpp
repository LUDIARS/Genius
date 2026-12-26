// Domain: service-link
#pragma once
//transport の値 (portus::Json) と、Genius の service が読み書きする値 (json::Value) の間の写し
#include <optional>
#include <string>

#include <celeritas/operation.hpp>
#include <portus/chain_message.hpp>
#include <portus/json.hpp>

#include "json/value.hpp"

namespace gn::wire {

json::Value from_wire(const portus::Json& value);
portus::Json to_wire(const json::Value& value);
//チェーンの要求の params から、ctx を除いたもの
json::Value chain_input(const celeritas::Request& request);
//チェーンの要求の ctx。形はもう確かめてある
portus::ChainContext chain_context(const celeritas::Request& request);

}
