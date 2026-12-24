// Domain: http-api
//@implements SPEC-GENIUS-HEALTH-READINESS
#include "api/dto.hpp"
#include "api/routes/routes.hpp"

namespace gn::api {

void register_health_routes(ApiRouter& router, const SharedServices& services) {
	//生存の確認に依存 (DB・Ollama) を混ぜない。混ぜると依存の遅れが「停止」に見える (spec/feature/operations.md §9)
	router.add("GET", "/healthz", [](const ApiRequest&) {
		json::Value body = json::Value::object();
		body.set("ok", true);
		return json_response(body);
	});
	//サービスをまたいで同じ形の生存の確認 (AIFormat RULE_SRE §2)。service は起動定義の code。/healthz は今までの呼び出し元のために残す
	router.add("GET", "/api/health", [services](const ApiRequest&) {
		json::Value body = json::Value::object();
		body.set("ok", true);
		body.set("service", "genius");
		body.set("version", services->health.version);
		return json_response(body);
	});
	router.add("GET", "/readyz", [services](const ApiRequest&) {
		const services::ReadinessStatus status = services->health.ready();
		return json_response(to_json(status), status.ok ? 200 : 503);
	});
}

}
