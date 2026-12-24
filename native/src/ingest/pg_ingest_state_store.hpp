// Domain: ingest-pipeline
#pragma once
//source ごとの読み込みの cursor (ingest_state) の PostgreSQL 版 (src/ingest/sqlite-ingest-stores.ts の SqliteIngestStateStore)
//  呼び出しごとに pool から接続を借りる (run は別スレッドで走るので、1 本の Session を共有しない)
#include <portus/db.hpp>

#include "clock/now_ms.hpp"
#include "ingest/ingest_ports.hpp"

namespace gn::ingest {

class PgIngestStateStore final : public IngestStateStore {
public:
	explicit PgIngestStateStore(portus::DbPool& pool, clock::Clock clock = {});

	//保存された cursor が読めなければ SourceReaderError
	std::optional<readers::ReaderCursor> get(const std::string& source) override;
	void set(const std::string& source, const readers::ReaderCursor& cursor) override;

private:
	portus::DbPool& pool_;
	clock::Clock clock_;
};

}
