// Domain: http-api
#pragma once
//経路の表 (Hono の使っている所だけ)。":name" は 1 区切りの変数。末尾の "/" と空の区切りは区別する (/a と /a/ は別)
//  区切ってから復号するので %2F は区切りにならない。復号できない区切りは元の綴りのまま比べる
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "api/http_message.hpp"

namespace gn::api {

using ApiHandler = std::function<ApiResponse(const ApiRequest& request)>;

class ApiRouter {
public:
	void add(std::string method, std::string_view pattern, ApiHandler handler);
	//一致すれば経路の変数を request.params に入れて handler を返す。HEAD は GET の経路で受ける
	const ApiHandler* match(ApiRequest& request) const;

private:
	struct Route {
		std::string method;
		std::vector<std::string> segments;
		ApiHandler handler;
	};
	std::vector<Route> routes_;
};

}
