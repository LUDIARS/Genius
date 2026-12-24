// Domain: ingest-pipeline
#include "ingest/run_notes.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "domain/safe_integer.hpp"
#include "json/parse.hpp"
#include "json/stringify.hpp"
#include "json/value.hpp"

namespace gn::ingest {
namespace {

bool is_count(const json::Value* value) {
	if (value == nullptr || !value->is_number()) return false;
	const double number = value->as_number();
	return std::isfinite(number) && std::trunc(number) == number && number >= 0 && number <= static_cast<double>(domain::MAX_SAFE_INTEGER);
}

std::optional<IngestElegantiaStats> decode_elegantia(const json::Value* raw, const std::string& run_id) {
	if (raw == nullptr || raw->is_null()) return std::nullopt;
	if (!raw->is_object() || !is_count(raw->find("registered")) || !is_count(raw->find("failed"))) {
		throw std::runtime_error("Ingest run " + run_id + " has an invalid elegantia field");
	}
	return IngestElegantiaStats{
		.registered = static_cast<std::int64_t>(raw->find("registered")->as_number()),
		.failed = static_cast<std::int64_t>(raw->find("failed")->as_number()),
	};
}

}

std::string encode_run_notes(const RunNotes& notes) {
	json::Value value = json::Value::object();
	value.set("status", notes.status);
	value.set("error", notes.error ? json::Value(*notes.error) : json::Value());
	value.set("failedDocuments", static_cast<double>(notes.failed_documents));
	if (notes.elegantia) {
		json::Value stats = json::Value::object();
		stats.set("registered", static_cast<double>(notes.elegantia->registered));
		stats.set("failed", static_cast<double>(notes.elegantia->failed));
		value.set("elegantia", std::move(stats));
	} else {
		value.set("elegantia", json::Value());
	}
	return json::stringify(value);
}

RunNotes decode_run_notes(const std::optional<std::string>& raw, const std::string& run_id) {
	if (!raw) throw std::runtime_error("Ingest run " + run_id + " has no status notes");
	json::Value value;
	try {
		value = json::parse(*raw);
	} catch (const std::exception&) {
		throw std::runtime_error("Ingest run " + run_id + " has invalid notes JSON");
	}
	const json::Value* status = value.is_object() ? value.find("status") : nullptr;
	if (status == nullptr || !status->is_string() || std::ranges::find(RUN_STATUSES, status->as_string()) == RUN_STATUSES.end()) {
		throw std::runtime_error("Ingest run " + run_id + " has an invalid status");
	}
	//Node 版は value.error が undefined のときも「null でも文字列でもない」として断る
	const json::Value* error = value.find("error");
	if (error == nullptr || !(error->is_null() || error->is_string())) {
		throw std::runtime_error("Ingest run " + run_id + " has an invalid error field");
	}
	//failedDocuments はこの欄を足した後の書き込みにだけある。古い行は 0。在るなら非負の安全な整数だけ
	const json::Value* failed = value.find("failedDocuments");
	if (failed != nullptr && !is_count(failed)) {
		throw std::runtime_error("Ingest run " + run_id + " has an invalid failedDocuments field");
	}
	return RunNotes{
		.status = status->as_string(),
		.error = error->is_null() ? std::nullopt : std::optional<std::string>(error->as_string()),
		.failed_documents = failed == nullptr ? 0 : static_cast<std::int64_t>(failed->as_number()),
		.elegantia = decode_elegantia(value.find("elegantia"), run_id),
	};
}

}
