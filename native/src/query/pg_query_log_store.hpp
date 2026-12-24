// Domain: query-retrieval
#pragma once
//検索ミスの計測の PostgreSQL 版 (src/query/query-log-store.ts の移植、spec/feature/active-questioning.md §1.2、W4b-4)
//  生の検索文を持つので、公開の書き出し・カードの DTO には出さない。保持期間は起動時 (create_query_log_store) と取り込みの後
//  (IngestQuestionHook) の delete_expired で守る。呼び出しごとに pool から接続を借りる (HTTP のスレッドと ingest の run から呼ばれる)
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <portus/db.hpp>

#include "clock/now_ms.hpp"
#include "ids/ulid.hpp"
#include "query/query_ports.hpp"

namespace gn::query {

struct QueryLogRecord {
	std::string id;
	std::string text;
	std::optional<std::string> domain;
	std::optional<std::string> visibility;
	std::optional<std::vector<std::string>> categories;
	std::optional<double> top_similarity;
	std::int64_t result_count = 0;
	std::int64_t created_at = 0;
};

struct PgQueryLogStoreOptions {
	clock::Clock clock{};			//空なら now_ms
	ids::IdFactory id_factory{};	//空なら ULID
};

class PgQueryLogStore final : public QueryLogPort {
public:
	explicit PgQueryLogStore(portus::DbPool& pool, PgQueryLogStoreOptions options = {});

	void record(const QueryLogEntry& entry) override;
	//期限切れの行を消して、消した数を返す。retention_days が正の整数でなければ std::invalid_argument
	std::int64_t delete_expired(std::int64_t retention_days);
	//質問の生成 (検索ミスの検出) と計測の確認のための読み出し。新しい順。limit が 1〜1024 (Portus の 1 回の行の上限) でなければ std::invalid_argument
	std::vector<QueryLogRecord> list(std::int64_t limit = 100);

private:
	portus::DbPool& pool_;
	clock::Clock clock_;
	ids::IdFactory id_factory_;
};

}
