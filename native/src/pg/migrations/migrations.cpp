// Domain: persistence-schema
#include "pg/migrations/migrations.hpp"

#include <array>

namespace gn::pg {

std::span<const PgMigration> all_pg_migrations() {
	static const std::array<PgMigration, 7> migrations{ baseline_v13(), v14_card_store(), v15_feedback_order(), v16_question_target_order(), v17_ingest_failure_mtime(), v18_outcome_proposals(), v19_service_chains() };
	return migrations;
}

}
