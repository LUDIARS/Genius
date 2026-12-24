// Domain: persistence-schema
#pragma once
//使い捨てのスキーマに PostgreSQL 版の全マイグレーションを当て、1 本の Session を開いた枠 (repository・service のテスト用)
#include <memory>

#include "pg/migrate.hpp"
#include "pg/session.hpp"
#include "pg_test_database.hpp"

namespace gn::test {

struct PgMigratedSession {
	TestSchema schema;
	std::unique_ptr<portus::DbPool> pool = migrated_pool(schema);
	pg::Session session{ *pool };

	static std::unique_ptr<portus::DbPool> migrated_pool(const TestSchema& schema) {
		auto pool = schema.pool();
		(void)pg::run_pg_migrations(*pool);
		return pool;
	}
};

}
