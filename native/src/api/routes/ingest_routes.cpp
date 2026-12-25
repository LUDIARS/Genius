// Domain: http-api
#include <algorithm>

#include "api/dto.hpp"
#include "api/input_reader.hpp"
#include "api/routes/routes.hpp"
#include "ingest/ingest_options.hpp"
#include "readers/source_reader.hpp"

namespace gn::api {
namespace {

using json::Value;

ingest::IngestOptions read_ingest(const Value& body) {
	InputReader reader;
	ingest::IngestOptions options;
	options.tier2 = false;
	options.allow_missing = false;
	options.retry_failed = false;
	if (const Value* object = reader.object(body)) {
		if (const Value* value = object->find("sources")) {
			if (const auto* items = reader.array(value, 1, std::nullopt)) {
				std::vector<std::string> sources;
				for (const Value& item : *items) sources.push_back(reader.one_of(&item, readers::SOURCE_NAMES).value_or(""));
				reader.check_size(*items, 1, std::nullopt);
				options.sources = std::move(sources);
			}
		}
		if (const Value* value = object->find("tier2")) options.tier2 = reader.boolean(value).value_or(false);
		const Value* budget = object->find("budgetFiles");
		if (budget != nullptr) options.budget_files = reader.integer(budget, { .min = 0, .exclusive_min = true });
		if (const Value* value = object->find("allowMissing")) options.allow_missing = reader.boolean(value).value_or(false);
		if (const Value* value = object->find("retryFailed")) options.retry_failed = reader.boolean(value).value_or(false);
		reader.reject_unknown_keys(*object, { "sources", "tier2", "budgetFiles", "allowMissing", "retryFailed" });
		if (!reader.aborted()) {
			if (*options.retry_failed && budget != nullptr) reader.fail("retryFailed does not accept budgetFiles");
			if (!*options.tier2 && budget != nullptr) reader.fail("budgetFiles requires tier2=true");
			if (!*options.tier2 && options.sources) {
				const auto found = std::ranges::find_if(*options.sources, [](const std::string& source) {
					return std::ranges::find(ingest::TIER_TWO_SOURCES, source) != ingest::TIER_TWO_SOURCES.end();
				});
				if (found != options.sources->end()) reader.fail("Tier 2 source requires tier2=true: " + *found);
			}
		}
	}
	reader.throw_if_failed();
	return options;
}

}

void register_ingest_routes(ApiRouter& router, const SharedServices& services) {
	router.add("POST", "/api/clone/ingest/run", [services](const ApiRequest& request) {
		const ingest::IngestOptions options = read_ingest(read_json(request));
		try {
			const ingest::IngestRunRecord run = services->ingest.start(options);
			Value body = Value::object();
			body.set("id", run.id);
			body.set("status", run.status);
			return json_response(body, 202);
		} catch (const ingest::IngestValidationError& error) {
			throw ApiInputError(error.what());
		} catch (const ingest::IngestSourceBusyError& error) {
			return error_response(error.what(), 409);
		}
	});

	//「失敗を抱えたまま completed-with-errors が続いている」を run の照会で見えるようにする (spec/feature/operations.md §4)
	router.add("GET", "/api/clone/ingest/runs/:id", [services](const ApiRequest& request) {
		const std::optional<ingest::IngestRunRecord> run = services->ingest.status(request.param("id"));
		if (!run) return error_response("Ingest run not found", 404);
		Value body = to_json(*run);
		body.set("unresolvedFailures", to_json(services->ingest.unresolved_failures(run->sources)));
		return json_response(body);
	});
}

}
