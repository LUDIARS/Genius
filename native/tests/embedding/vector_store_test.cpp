// Domain: embedding
//test/vector-store.test.ts の移植 (SQLite 版、vec0)。ケースは vector_store_cases.inc
#include <string>

#include "cards/card_repository.hpp"
#include "embedding/vector_store.hpp"
#include "migrated_db.hpp"

namespace {

struct Fixture {
	lapilli::sqlite::Database database = gn::test::migrated_database();
	int sequence = 0;
	gn::cards::CardRepository cards{ database, { [this] { return "card-" + std::to_string(++sequence); }, [this] { return std::int64_t{ sequence }; } } };
	gn::embedding::VectorStore vectors{ database };

	gn::embedding::VectorStore make_store(int dimension) { return gn::embedding::VectorStore(database, dimension); }
	gn::domain::CloneCard make(const std::string& domain, const std::string& visibility, const std::string& name, double confidence) {
		gn::domain::CreateCardInput in;
		in.domain = domain;
		in.visibility = visibility;
		in.situation = name + " situation";
		in.judgment = name + " judgment";
		in.rationale = name + " rationale";
		in.confidence = confidence;
		in.source_ref = "memory:" + name;
		return cards.create(in);
	}
};

}

#include "vector_store_cases.inc"

GN_TEST_MAIN()
