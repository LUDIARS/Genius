// Domain: http-api
#pragma once
//HTTP の要求と応答 (通信の層に依らない形)。App はこれだけを見るので、テストはソケットを開かずに経路を動かせる
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "json/value.hpp"

namespace gn::api {

struct ApiRequest {
	std::string method;	//大文字
	std::string path;	//? より前。パーセント復号しない
	//クエリ。同じ key は最初の値だけを持つ (Hono の c.req.query() と同じ)。値はすべて文字列
	json::Value query = json::Value::object();
	std::optional<std::string> origin{};
	std::optional<std::string> content_type{};
	std::string body{};
	//経路の変数 (App が入れる)。値は復号済み
	std::map<std::string, std::string, std::less<>> params{};

	const std::string& param(std::string_view name) const { return params.find(name)->second; }
};

struct ApiResponse {
	int status = 200;
	std::string body;	//空なら本文なし
	std::vector<std::pair<std::string, std::string>> headers{};
};

ApiResponse json_response(const json::Value& body, int status = 200);
//{ "error": message }
ApiResponse error_response(const std::string& message, int status);

//クエリ文字列 ("a=1&b=x+y")。+ は空白、%xx は復号し、復号できない値はそのまま残す
json::Value parse_query(std::string_view query);
//本文を JSON として読む。読めなければ ApiInputError ("Request body must contain valid JSON")
json::Value read_json(const ApiRequest& request);

}
