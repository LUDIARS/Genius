// Domain: elegantia-route
#pragma once
//POST /api/antipatterns のクライアント (src/elegantia/elegantia-client.ts の移植)
//  Elegantia は同じ sourceRef を冪等に扱う (201 = 新規 / 200 = 既存) ので、outbox の再送で二重登録にはならない
#include <cstdint>
#include <stdexcept>
#include <string>

#include "elegantia/antipattern_payload.hpp"
#include "net/fetch.hpp"

namespace gn::elegantia {

struct ElegantiaRegistration {
	std::string id;
	bool created = false;

	bool operator==(const ElegantiaRegistration&) const = default;
};

//登録の失敗。カード本文・応答本文は載せない (HTTP status だけ)
class ElegantiaRequestError : public std::runtime_error {
public:
	explicit ElegantiaRequestError(const std::string& message) : std::runtime_error(message) {}
};

//登録先の口。届かない・200 / 201 以外・応答の形が違うときは投げる (失敗を握りつぶさない)
class ElegantiaAntipatternSink {
public:
	virtual ~ElegantiaAntipatternSink() = default;
	virtual ElegantiaRegistration register_antipattern(const ElegantiaAntipatternInput& input) = 0;
};

struct ElegantiaClientOptions {
	std::string base_url;	//loopback だけ (Elegantia の POST は 127.0.0.1 からしか受け付けない)
	std::int64_t timeout_ms = 0;
	net::Fetch fetch{};
};

class ElegantiaClient final : public ElegantiaAntipatternSink {
public:
	//base_url が loopback でなければ config::ConfigError、timeout_ms が正の安全な整数でなければ std::invalid_argument
	explicit ElegantiaClient(ElegantiaClientOptions options);

	//投げるのは ElegantiaRequestError だけ
	ElegantiaRegistration register_antipattern(const ElegantiaAntipatternInput& input) override;

private:
	std::string url_;
	int timeout_ms_;
	net::Fetch fetch_;
};

}
