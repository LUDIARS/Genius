// Domain: persistence-schema
#pragma once
//PostgreSQL 版のマイグレーション 1 本。libpq の拡張プロトコルは 1 回に 1 文しか送れないので、文を並べて持つ
#include <span>
#include <string_view>

namespace gn::pg {

struct PgMigration {
	int version;
	std::string_view name;
	std::span<const std::string_view> statements;
};

}
