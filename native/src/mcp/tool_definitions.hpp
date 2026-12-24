// Domain: external-supply
#pragma once
//MCP の道具の定義 (tools/list の応答)。文面と JSON Schema は Node 版 (src/mcp/create-server.ts を SDK が書き出したもの) と同じ
#include "json/value.hpp"

namespace gn::mcp {

//tools の配列。genius_query と genius_card_feedback
json::Value tool_definitions();

}
