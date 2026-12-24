// Domain: ingest-pipeline
#pragma once
//IngestService を PostgreSQL の store で組むテストの枠 (TS 版のテストは SQLite の store で組む)
#include <atomic>
#include <memory>
#include <string>

#include "ingest/ingest_fakes.hpp"
#include "ingest/ingest_service.hpp"
#include "ingest/pg_ingest_failure_store.hpp"
#include "ingest/pg_ingest_run_store.hpp"
#include "ingest/pg_ingest_state_store.hpp"
#include "pg_migrated_session.hpp"

namespace gn::test {

struct PgIngestHarness {
	TestSchema schema;
	std::unique_ptr<portus::DbPool> pool = PgMigratedSession::migrated_pool(schema);
	std::atomic<int> run_counter{ 0 };
	ingest::PgIngestRunStore runs{ *pool, { .clock = [] { return std::int64_t{ 1 }; }, .id_factory = [this] { return "run-" + std::to_string(++run_counter); } } };
	ingest::PgIngestStateStore state{ *pool };
	ingest::PgIngestFailureStore failures{ *pool };
	MemoryLogger logger;
	MemoryNotifier notifier;
	Warnings warnings;

	struct Wiring {
		ingest::DocumentDistiller& distiller;
		ingest::ReaderResolver& readers;
		ingest::IngestCompletionHook* completion_hook = nullptr;
		ingest::IngestElegantiaRoute* elegantia_route = nullptr;
		ingest::IngestRunNotifier* notifier = nullptr;
		ingest::IngestFailureStore* failures = nullptr;	//nullptr なら PostgreSQL の store
		ingest::IngestLogger* logger = nullptr;	//nullptr なら MemoryLogger
		std::chrono::milliseconds list_timeout{ 120'000 };
		std::chrono::milliseconds read_timeout{ 60'000 };
	};

	std::unique_ptr<ingest::IngestService> service(const Wiring& wiring) {
		return std::make_unique<ingest::IngestService>(ingest::IngestServiceDependencies{
			.clock = [] { return std::int64_t{ 1 }; },
			.distiller = wiring.distiller,
			.failures = wiring.failures != nullptr ? *wiring.failures : failures,
			.logger = wiring.logger != nullptr ? *wiring.logger : logger,
			.notifier = wiring.notifier,
			.completion_hook = wiring.completion_hook,
			.elegantia_route = wiring.elegantia_route,
			.readers = wiring.readers,
			.runs = runs,
			.state = state,
			.warning_sink = warnings.sink(),
			.reader_list_timeout = wiring.list_timeout,
			.reader_read_timeout = wiring.read_timeout,
		});
	}
};

inline distill::DistillationResult cards(int created, int merged = 0) { return { .cards_created = created, .cards_merged = merged }; }

}
