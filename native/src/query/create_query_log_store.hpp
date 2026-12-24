// Domain: query-retrieval
#pragma once
//検索ミスの計測の起動の配線 (src/query/create-query-log-store.ts の移植、spec/feature/active-questioning.md §1.2)
//  - 保持期間は「これから記録するか」と別に、起動のたびに守る。enabled を false にしただけで、過去の生の検索文が無期限に残らないように
//  - 無効にするのはよいが、黙って無効にはしない
#include <memory>

#include <portus/db.hpp>

#include "config/types.hpp"
#include "log/warning_sink.hpp"
#include "query/pg_query_log_store.hpp"

namespace gn::query {

//無効なら nullptr
std::unique_ptr<PgQueryLogStore> create_query_log_store(const config::QueryLogConfig& query_log, portus::DbPool& pool, log::WarningSink warning_sink = {});

}
