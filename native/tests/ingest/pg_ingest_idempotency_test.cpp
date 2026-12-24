// Domain: ingest-pipeline
//test/ingest/ingest-idempotency.test.ts の移植 (PostgreSQL 版、W4b-4)。ケース名は TS の it('…') と同じ
#include <string>

#include "check.hpp"
#include "ingest/pg_ingest_harness.hpp"
#include "services/card_service_fixture.hpp"

using namespace gn;
using namespace gn::test;

GN_TEST("does not create a second card when the same source is ingested twice") {
	PgIngestHarness harness;
	FixedEmbedder embedder;
	PassThroughGate gate;
	services::CardService cards({ .pool = *harness.pool, .embedder = embedder, .public_card_gate = gate });

	ScriptedReader reader("memory", 1);
	const auto descriptor = descriptor_of("memory", 1, "fixture.md", 1);
	reader.list = [&](const std::optional<readers::ReaderCursor>& cursor, const readers::ListDocumentsOptions&) {
		readers::SourceDocumentBatch batch;
		batch.next_cursor = cursor ? *cursor : cursor_at(1, "fixture.md");
		if (!cursor) batch.documents.push_back(descriptor);
		return batch;
	};
	reader.read = [&](const readers::SourceDocumentDescriptor& requested) { return document_of(requested, "A synthetic decision"); };
	FunctionResolver readers([&](const std::string& source) -> readers::SourceReader* { return source == "memory" ? &reader : nullptr; });
	FunctionDistiller distiller([&](const readers::SourceDocument& document) {
		domain::CreateCardInput in;
		in.domain = "work";
		in.visibility = "public";
		in.situation = "A choice is available";
		in.judgment = "Choose the reversible action";
		in.rationale = "It preserves information";
		in.tags = { "fixture" };
		in.confidence = 1;
		in.source_ref = document.source_ref + "#card-001";
		in.source_tier = 1;
		(void)cards.save_with_embedding(in);
		return test::cards(1);
	});
	const auto service = harness.service({ .distiller = distiller, .readers = readers });

	ingest::IngestOptions options;
	options.sources = std::vector<std::string>{ "memory" };
	const auto first = service->start(options);
	GN_CHECK_EQ(service->wait(first.id).status, std::string("completed"));
	const auto second = service->start(options);
	GN_CHECK_EQ(service->wait(second.id).status, std::string("completed"));

	cards::CardCountOptions all;
	all.include_superseded = true;
	GN_CHECK_EQ(cards.count(all), std::int64_t{ 1 });
	GN_CHECK_EQ(harness.runs.get(first.id)->totals.files_processed, std::int64_t{ 1 });
	GN_CHECK_EQ(harness.runs.get(second.id)->totals.files_processed, std::int64_t{ 0 });
}

GN_TEST_MAIN()
