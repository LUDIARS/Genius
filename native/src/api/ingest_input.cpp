// Domain: http-api
#include "api/ingest_input.hpp"

#include <algorithm>

#include "api/input_reader.hpp"
#include "ingest/ingest_options.hpp"
#include "readers/source_reader.hpp"

namespace gn::api {

using json::Value;

ingest::IngestOptions read_ingest_options(const Value& body) {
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
