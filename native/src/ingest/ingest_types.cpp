// Domain: ingest-pipeline
#include "ingest/ingest_types.hpp"

#include <algorithm>

#include "ingest/failure_classification.hpp"
#include "json/stringify.hpp"
#include "json/value.hpp"

namespace gn::ingest {

bool is_ingest_error_kind(std::string_view value) {
	return value == SOURCE_READ_FAILED || value == EMBEDDING_FAILED || value == DISTILLATION_OUTPUT_INVALID || value == PROCESSING_FAILED;
}

std::string ingest_log_line(const IngestLogEntry& entry) {
	json::Value line = json::Value::object();
	line.set("at", entry.at);
	line.set("runId", entry.run_id);
	line.set("source", entry.source);
	line.set("event", entry.event);
	if (entry.reason) line.set("reason", *entry.reason);
	line.set("filesProcessed", static_cast<double>(entry.totals.files_processed));
	line.set("cardsCreated", static_cast<double>(entry.totals.cards_created));
	line.set("cardsMerged", static_cast<double>(entry.totals.cards_merged));
	line.set("skipped", static_cast<double>(entry.totals.skipped));
	if (entry.source_ref) line.set("sourceRef", *entry.source_ref);
	if (entry.error_kind) line.set("errorKind", *entry.error_kind);
	if (entry.elegantia) {
		json::Value stats = json::Value::object();
		stats.set("registered", static_cast<double>(entry.elegantia->registered));
		stats.set("failed", static_cast<double>(entry.elegantia->failed));
		line.set("elegantia", std::move(stats));
	}
	return json::stringify(line) + "\n";
}

}
