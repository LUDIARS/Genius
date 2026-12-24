// Domain: persistence-schema
#include "pg/migrate.hpp"

#include <charconv>
#include <optional>
#include <stdexcept>
#include <string>

#include "pg/session.hpp"

namespace gn::pg {
namespace {

constexpr std::chrono::seconds MIGRATION_BUDGET{ 120 };

void require_ascending(std::span<const PgMigration> migrations) {
	int previous = 0;
	for (const auto& migration : migrations) {
		if (migration.version <= previous) {
			throw std::invalid_argument("PostgreSQL migrations must have strictly ascending positive versions (at " + std::to_string(migration.version) + ")");
		}
		previous = migration.version;
	}
}

int parse_int(const std::optional<std::string>& text, std::string_view what) {
	int value = 0;
	if (!text) throw std::runtime_error(std::string(what) + " was NULL");
	const auto* end = text->data() + text->size();
	const auto [ptr, ec] = std::from_chars(text->data(), end, value);
	if (ec != std::errc{} || ptr != end) throw std::runtime_error(std::string(what) + " is not an integer: " + *text);
	return value;
}

void require_server_version(Session& session) {
	const auto rows = session.query("SELECT current_setting('server_version_num')", {}, 1);
	if (rows.size() != 1 || rows[0].size() != 1) throw std::runtime_error("server_version_num returned an unexpected shape");
	const int version = parse_int(rows[0][0], "server_version_num");
	if (version < MINIMUM_SERVER_VERSION) {
		throw std::runtime_error("Genius needs PostgreSQL 16 or later (server_version_num=" + std::to_string(version) + ")");
	}
}

//ロックの後に作るので、同時に走った 2 本が CREATE TABLE IF NOT EXISTS で競り合わない
constexpr std::string_view CREATE_LEDGER = R"(CREATE TABLE IF NOT EXISTS schema_migrations (
	version INTEGER PRIMARY KEY,
	name TEXT NOT NULL,
	applied_at BIGINT NOT NULL
))";

}

std::vector<int> run_pg_migrations(portus::DbPool& pool, std::span<const PgMigration> migrations, const clock::Clock& now) {
	require_ascending(migrations);
	Session session(pool, MIGRATION_BUDGET);
	require_server_version(session);

	const std::string lock_key = std::to_string(MIGRATION_LOCK_KEY);
	std::vector<int> applied;
	for (const auto& migration : migrations) {
		const std::string version = std::to_string(migration.version);
		const bool did_apply = session.transaction([&] {
			(void)session.query("SELECT pg_advisory_xact_lock($1::bigint)", { lock_key }, 1);
			session.execute(CREATE_LEDGER);
			if (!session.query("SELECT 1 FROM schema_migrations WHERE version = $1::integer", { version }, 1).empty()) return false;
			for (const auto statement : migration.statements) session.execute(statement);
			const std::string applied_at = std::to_string(now());
			session.execute("INSERT INTO schema_migrations (version, name, applied_at) VALUES ($1::integer, $2, $3::bigint)",
				{ version, migration.name, applied_at });
			return true;
		});
		if (did_apply) applied.push_back(migration.version);
	}
	return applied;
}

}
