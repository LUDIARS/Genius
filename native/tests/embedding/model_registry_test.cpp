// Domain: embedding
//embedding/model_registry の SQLite 版のテスト。ケースは model_registry_cases.inc
#include "embedding/model_registry.hpp"
#include "migrated_db.hpp"

namespace {

struct Fixture {
	lapilli::sqlite::Database database = gn::test::migrated_database();
	gn::embedding::EmbeddingModelRegistry registry() { return gn::embedding::EmbeddingModelRegistry(database); }
};

}

#include "model_registry_cases.inc"

GN_TEST_MAIN()
