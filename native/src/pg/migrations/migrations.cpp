#include "pg/migrations/migrations.hpp"

#include <array>

namespace gn::pg {

std::span<const PgMigration> all_pg_migrations() {
	static const std::array<PgMigration, 2> migrations{ baseline_v13(), v14_card_store() };
	return migrations;
}

}
