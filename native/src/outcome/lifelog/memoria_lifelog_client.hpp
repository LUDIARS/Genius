// Domain: judgment-outcome
#pragma once
//Memoria の行動ログの API を GET だけで読む口 (制限は readers/memoria_reader と同じ: loopback だけ・リダイレクト禁止・時間切れ)
//  404 (その Memoria にまだ無い API) だけは nullopt にして呼び出し側が種類ごと飛ばす。ほかの失敗は LifelogReadError。
//  文面には送り先の path だけを入れ、応答の本文は写さない
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

#include "json/value.hpp"
#include "net/fetch.hpp"

namespace gn::outcome {

class LifelogReadError : public std::runtime_error {
public:
	explicit LifelogReadError(const std::string& message) : std::runtime_error(message) {}
};

struct MemoriaLifelogClientOptions {
	std::string base_url;	//loopback の http(s) でなければ config::ConfigError
	net::Fetch fetch{};		//空なら portus::fetch
	std::optional<std::int64_t> timeout_ms{};	//1 回の GET の上限。無ければ 30 秒
};

class MemoriaLifelogClient {
public:
	explicit MemoriaLifelogClient(MemoriaLifelogClientOptions options);

	//endpoint は "/api/…"。応答はオブジェクトでなければ LifelogReadError
	std::optional<json::Value> get(const std::string& endpoint) const;

private:
	std::string base_url_;
	net::Fetch fetch_;
	int timeout_ms_ = 0;
};

}
