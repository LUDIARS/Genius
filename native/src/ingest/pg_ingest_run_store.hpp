// Domain: ingest-pipeline
#pragma once
//ingest の run (distill_runs) の PostgreSQL 版 (src/ingest/sqlite-ingest-stores.ts の SqliteIngestRunStore)
//  status・error・失敗の件数・Elegantia の件数は notes の JSON に入れる (Node 版と同じ綴り)。呼び出しごとに pool から接続を借りる
#include <portus/db.hpp>

#include "clock/now_ms.hpp"
#include "ids/ulid.hpp"
#include "ingest/ingest_ports.hpp"
#include "ingest/run_notes.hpp"

namespace gn::ingest {

struct PgIngestRunStoreOptions {
	clock::Clock clock{};
	ids::IdFactory id_factory{};
};

class PgIngestRunStore final : public IngestRunStore {
public:
	explicit PgIngestRunStore(portus::DbPool& pool, PgIngestRunStoreOptions options = {});

	IngestRunRecord create(const std::vector<std::string>& sources) override;
	//知らない run なら std::runtime_error "Unknown ingest run: <id>"
	void progress(const std::string& id, const IngestTotals& totals) override;
	void finish(const std::string& id, const IngestTotals& totals, std::string_view status, std::int64_t failed_documents,
		const std::optional<IngestElegantiaStats>& elegantia) override;
	void fail(const std::string& id, const IngestTotals& totals, const std::string& error, std::int64_t failed_documents) override;
	//notes や source の並びが読めなければ std::runtime_error
	std::optional<IngestRunRecord> get(const std::string& id) override;
	std::vector<std::string> fail_unfinished(const std::vector<std::string>& active, const std::string& error) override;

private:
	void update_finished(const std::string& id, const IngestTotals& totals, const RunNotes& notes);

	portus::DbPool& pool_;
	clock::Clock clock_;
	ids::IdFactory id_factory_;
};

}
