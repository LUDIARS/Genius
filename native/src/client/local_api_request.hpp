// Domain: http-api
#pragma once
//Genius 自身の HTTP API への要求に共通の決まり (待ち時間・応答の大きさ・JSON の読み書き)
#include <string_view>

#include <portus/net.hpp>

#include "json/value.hpp"

namespace gn::client {

//回答・検索は LLM と埋め込みを待つので長めに待つ (Node の fetch が応答の頭を待つ 300 秒に合わせる)
inline constexpr int LOCAL_API_TIMEOUT_MS = 300'000;
//50 件の検索 × 100 枚のカードが収まる大きさ
inline constexpr std::size_t MAX_LOCAL_API_RESPONSE_BYTES = 256u * 1024u * 1024u;

//body があれば JSON の本文と content-type を付ける
portus::FetchRequest local_api_request(const char* method, const json::Value* body);
//Response#text → JSON.parse と同じに読む。読めなければ json::ParseError
json::Value parse_local_api_body(std::string_view body);

}
