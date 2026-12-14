#include "pg/migrations/migrations.hpp"

#include <array>

namespace gn::pg {

std::span<const PgMigration> all_pg_migrations() {
	static const std::array<PgMigration, 1> migrations{ baseline_v13() };
	return migrations;
}

}
