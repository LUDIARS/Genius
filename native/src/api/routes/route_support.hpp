// Domain: http-api
//@spec HTTP API (port 4230, Hono)
#pragma once
//経路に共通の読み方と、カードに付く記録 (評価・outcome・席) の失敗の写し方
#include <concepts>
#include <cstdint>
#include <string>
#include <utility>

#include "api/http_message.hpp"
#include "api/input_reader.hpp"
#include "cards/card_discarded_error.hpp"
#include "cards/card_not_found_error.hpp"

namespace gn::api {

//無いカードは 404、捨てたカードは 409。ほかの例外はそのまま
template <std::invocable Handler>
ApiResponse card_scoped(Handler handler) {
	try {
		return handler();
	} catch (const cards::CardNotFoundError&) {
		return error_response("Card not found", 404);
	} catch (const cards::CardDiscardedError& error) {
		return error_response(error.what(), 409);
	}
}

struct Page {
	std::int64_t limit = 50;
	std::int64_t offset = 0;
};

//クエリの limit (1〜max_limit、既定 50) と offset (0 以上)
inline Page read_page(InputReader& reader, const json::Value& query, std::int64_t max_limit) {
	Page page;
	if (const json::Value* limit = query.find("limit")) page.limit = reader.coerced_integer(limit, { .min = 1, .max = max_limit }).value_or(0);
	if (const json::Value* offset = query.find("offset")) page.offset = reader.coerced_integer(offset, { .min = 0 }).value_or(0);
	return page;
}

}
