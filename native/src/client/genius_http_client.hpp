// Domain: http-api
#pragma once
//Genius 自身の HTTP API のクライアント (src/client/genius-http-client.ts の移植)。CLI・評価・MCP が使う。リダイレクトには従わない
//@implements SPEC-GENIUS-CARD-FEEDBACK-HTTP
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "config/load_config.hpp"
#include "json/value.hpp"
#include "net/fetch.hpp"

namespace gn::client {

//要求の失敗。応答の本文は文面に写さない。status は 2xx 以外の応答のときだけ
class GeniusHttpClientError : public std::runtime_error {
public:
	explicit GeniusHttpClientError(const std::string& message, std::optional<int> status_ = std::nullopt)
		: std::runtime_error(message), status(status_) {}
	std::optional<int> status;
};

struct GeniusHttpClientOptions {
	std::string base_url;	//loopback の http だけ (normalize_loopback_base_url)
	net::Fetch fetch{};	//空なら portus::fetch
};

//入力と応答の形は client/contracts.hpp。入力の誤りは ClientInputError
class GeniusHttpClient {
public:
	explicit GeniusHttpClient(GeniusHttpClientOptions options);

	json::Value query(const json::Value& input) const;
	//全部の検索文を 1 回の要求で引く (/api/clone/query-batch、埋め込みは 1 往復)
	std::vector<json::Value> query_many(std::span<const json::Value> inputs) const;
	//完了の判定には is_ingest_run_finished / is_ingest_run_successful を使う
	json::Value get_ingest_run(const std::string& id) const;
	//public のカードしか見せていない経路 (MCP) は public_only を立てる (sensitive の id はサーバが 403 で断る)
	json::Value send_card_feedback(const json::Value& input, bool public_only = false) const;

private:
	json::Value request(const std::string& path, const char* method, const json::Value* body, const std::string& label) const;

	std::string base_url_;
	net::Fetch fetch_;
};

//GENIUS_BASE_URL があればそれ、無ければ設定の port へ繋ぐ。設定は GENIUS_BASE_URL が無いときだけ読む
GeniusHttpClient create_genius_http_client(const config::LoadConfigOptions& options, net::Fetch fetch = {});

}
