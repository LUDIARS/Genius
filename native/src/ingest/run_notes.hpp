// Domain: ingest-pipeline
#pragma once
//distill_runs.notes の JSON (status・error・failedDocuments・elegantia) の読み書き (src/ingest/sqlite-ingest-stores.ts)
//  Node 版と同じ JSON を書き、同じ規則で読む (DB を Node 版から引き継ぐため)
#include <cstdint>
#include <optional>
#include <string>

#include "ingest/ingest_types.hpp"

namespace gn::ingest {

struct RunNotes {
	std::string status;
	std::optional<std::string> error;
	std::int64_t failed_documents = 0;
	std::optional<IngestElegantiaStats> elegantia;

	bool operator==(const RunNotes&) const = default;
};

//JSON.stringify({ status, error, failedDocuments, elegantia }) と同じ綴り
std::string encode_run_notes(const RunNotes& notes);

//読めない・status が語彙に無い・数が非負の安全な整数でなければ std::runtime_error (run id を付ける)。
//failedDocuments の無い古い行は 0、elegantia の無い行は null として読む
RunNotes decode_run_notes(const std::optional<std::string>& raw, const std::string& run_id);

}
