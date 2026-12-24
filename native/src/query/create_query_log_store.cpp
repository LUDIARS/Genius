// Domain: query-retrieval
#include "query/create_query_log_store.hpp"

#include <string>

namespace gn::query {

std::unique_ptr<PgQueryLogStore> create_query_log_store(const config::QueryLogConfig& query_log, portus::DbPool& pool, log::WarningSink warning_sink) {
	const log::WarningSink warn = warning_sink ? std::move(warning_sink) : log::stderr_warning_sink();
	auto store = std::make_unique<PgQueryLogStore>(pool);
	const std::int64_t deleted = store->delete_expired(query_log.retention_days);
	if (deleted > 0) warn("[query-log] deleted " + std::to_string(deleted) + " expired entries");
	if (!query_log.enabled) {
		warn("[query-log] query logging is disabled (queryLog.enabled is false)");
		return nullptr;
	}
	return store;
}

}
