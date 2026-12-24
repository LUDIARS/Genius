// Domain: ingest-pipeline
#pragma once
//失敗した文書 (ingest_failures) の PostgreSQL 版 (src/ingest/sqlite-ingest-failure-store.ts)。本文は残さない (operations.md §4)
//  呼び出しごとに pool から接続を借りる。並びは failed_at、source、locator (source と locator はバイト順 = SQLite と同じ)
#include <portus/db.hpp>

#include "clock/now_ms.hpp"
#include "ingest/ingest_ports.hpp"

namespace gn::ingest {

class PgIngestFailureStore final : public IngestFailureStore {
public:
	explicit PgIngestFailureStore(portus::DbPool& pool, clock::Clock clock = {});

	//同じ (source, locator) があれば書き換えて未解決に戻す
	void record(const IngestFailureInput& failure) override;
	void resolve(const std::string& source, const std::string& locator) override;
	//source や error_kind が語彙に無い行は std::runtime_error
	std::vector<IngestFailureRecord> list_unresolved(const std::vector<std::string>& sources = {}) override;
	std::int64_t count_unresolved(const std::vector<std::string>& sources = {}) override;

private:
	portus::DbPool& pool_;
	clock::Clock clock_;
};

}
