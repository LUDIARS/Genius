// Domain: http-api
#include "api/dto.hpp"
#include "api/ingest_input.hpp"
#include "api/input_reader.hpp"
#include "api/routes/routes.hpp"
#include "ingest/ingest_options.hpp"

namespace gn::api {

using json::Value;

void register_ingest_routes(ApiRouter& router, const SharedServices& services) {
	router.add("POST", "/api/clone/ingest/run", [services](const ApiRequest& request) {
		const ingest::IngestOptions options = read_ingest_options(read_json(request));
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
