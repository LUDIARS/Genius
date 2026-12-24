// Domain: persistence-schema
#pragma once
//libpq の 1 往復 (Actio の postgres_wire と同じ方式)。どの待ちも同じ絶対の期限で切る (非同期の API と poll)
#include <memory>
#include <optional>
#include <string>

#include <libpq-fe.h>
#include <portus/db.hpp>

#include "pg/pool_policy.hpp"

namespace gn::pg {

using PgHandle = std::unique_ptr<PGconn, decltype(&PQfinish)>;
using PgResult = std::unique_ptr<PGresult, decltype(&PQclear)>;

//URL を libpq の規則で読み、書かれた options の値を返す (無ければ空)。読めなければ nullopt。
//connect の keys に options を渡すと URL の値を丸ごと置き換えるので、先に読み出して繋げる
std::optional<std::string> url_options(const std::string& url);
//接続を張る。url は libpq の接続文字列 (postgres:// の URI)。失敗は portus::DbDisconnected、期限切れは portus::DbTimeout
PgHandle connect(const std::string& url, const PoolPolicy& policy, portus::DbDeadline deadline);
//期限を過ぎていれば portus::DbTimeout
void require_time(portus::DbDeadline deadline);
//文字列の引数を束ねて 1 行ずつ返す形で送る
void send_query(PGconn& connection, const portus::DbQuery& query, portus::DbDeadline deadline);
//次の結果。文が終われば空
PgResult read_result(PGconn& connection, portus::DbDeadline deadline);
//1 行を Portus の結果の予算の中へ写す
void append_row(const PGresult& row, portus::DbResult& result);

}
