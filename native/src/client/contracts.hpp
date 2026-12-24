// Domain: http-api
#pragma once
//Genius の HTTP API を外から使うときの入力と応答の約束 (src/client/{query,feedback,ingest-run}-contract.ts の移植)
//  入力も応答も JSON の値のまま扱い、検証して決まった key の並びに整える。文面の頭には場所が付く ("cards.0.id: …")
//  応答の知らない key は捨てて読む (サーバのほうが先に新しくなっても、使える項目は使えるように)。
//  Node 版は .strict() で断るため、サーバが足した decidedBy などのあるカードを 1 枚でも返すと検索ごと落ちる
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "json/value.hpp"

namespace gn::client {

//渡した入力の誤り (要求は送っていない)
class ClientInputError : public std::invalid_argument {
public:
	using std::invalid_argument::invalid_argument;
};

//応答が約束と違う。what() は場所付きの文面だけ
class ResponseContractError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

//{ text, domain?, visibility?, categories?, k? }。知らない key は断る
json::Value parse_query_input(const json::Value& input);
//{ cardId, rating, queryId?, source?, note? }
json::Value parse_feedback_input(const json::Value& input);

//{ cards: [...], tookMs }
json::Value parse_query_result(const json::Value& body);
//{ results: [{ cards, tookMs }, ...] }
json::Value parse_query_batch_result(const json::Value& body);
//{ id, summary, archived }
json::Value parse_feedback_result(const json::Value& body);
//GET /api/clone/ingest/runs/:id。elegantia の無い古いサーバの応答は null として読む
json::Value parse_ingest_run(const json::Value& body);

//run が終わったか (成功・失敗を問わない)
bool is_ingest_run_finished(std::string_view status);
//正常終了として扱ってよいか。completed-with-errors も正常終了 (spec/feature/operations.md §4)
bool is_ingest_run_successful(std::string_view status);

//外へ渡してよい形 (検索の結果から id や出典を落とす)。public でないカードが混ざっていれば std::logic_error
json::Value to_public_query_result(const json::Value& result);

}
