// Domain: embedding
//test/reembed.test.ts の移植 (SQLite 版)。ケースは reembed_cases.inc
#include "cards/card_repository.hpp"
#include "embedding/embedding_cache.hpp"
#include "embedding/model_registry.hpp"
#include "embedding/reembed.hpp"
#include "embedding/vector_store.hpp"
#include "migrated_db.hpp"

namespace {

struct Fixture {
	lapilli::sqlite::Database database = gn::test::migrated_database();
	int id = 0;
	gn::cards::CardRepository cards{ database, { [this] { return "card-" + std::to_string(++id); }, [this] { return std::int64_t{ id }; } } };
	gn::embedding::EmbeddingCache cache{ database, { [] { return std::int64_t{ 1 }; } } };
	gn::embedding::EmbeddingModelRegistry models{ database };
	gn::embedding::VectorStore vectors{ database };

	gn::embedding::ReembedService service(gn::embedding::EmbeddingClient& client, gn::embedding::ReembedOptions options) {
		return gn::embedding::ReembedService(database, cards, cache, client, models, vectors, options);
	}
};

}

#include "reembed_cases.inc"

GN_TEST_MAIN()
