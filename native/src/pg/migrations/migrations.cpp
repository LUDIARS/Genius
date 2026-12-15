#include "pg/migrations/migrations.hpp"

#include <array>

namespace gn::pg {

std::span<const PgMigration> all_pg_migrations() {
	static const std::array<PgMigration, 3> migrations{ baseline_v13(), v14_card_store(), v15_feedback_order() };
	return migrations;
}

}
